#pragma once

#include "../model/Kit.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>

namespace morpheme
{
    struct GlobalParams
    {
        float pitchSemis   = 0.0f;
        float formantSemis = 0.0f;
        float glideMs      = 0.0f;
        float velSens      = 0.7f;
        float attack = 0.002f, decay = 0.2f, sustain = 1.0f, release = 0.08f; // seconds / level
        int   filterType   = 0;      // 0 off, 1 LP, 2 HP, 3 BP
        float cutoffHz     = 20000.0f;
        float resonance    = 0.2f;   // 0..1
        float outputGain   = 1.0f;
        int   polyphony    = 16;
        bool  gateMode     = false;  // false = one-shot
        bool  chromatic    = false;  // false = one slice per key
        int   rootNote     = 60;
        float bendRange    = 2.0f;
        int   chromaticSlice = 0;
    };

    //==========================================================================
    /** Zavalishin TPT state-variable filter, one channel. */
    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        void reset() { ic1 = ic2 = 0.0f; }
        inline float process (float x, float g, float k, int type) noexcept
        {
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            switch (type)
            {
                case 1: return v2;
                case 2: return x - k * v1 - v2;
                case 3: return v1 * k;
                default: return x;
            }
        }
    };

    //==========================================================================
    class SamplerEngine
    {
    public:
        static constexpr int kMaxVoices = 48;
        static constexpr int kMaxGrains = 12;

        struct VoiceInfo
        {
            std::atomic<int> slice { -1 };
            std::atomic<double> position { 0.0 };  // source frames
            std::atomic<float> level { 0.0f };
        };

        void prepare (double sampleRate, int /*maxBlock*/)
        {
            sr = sampleRate;
            for (auto& v : voices)
            {
                v.env.setSampleRate (sr);
                v.active = false;
                v.kit.reset();
            }
            lastPitch = 0.0f;
            anyActiveRecently = false;
        }

        /** Audio thread: the kit new voices will play. */
        void setKit (const KitPtr& k) noexcept { kit = k; }

        void noteOn (int note, float velocity, const GlobalParams& gp, float extraSemis = 0.0f)
        {
            if (kit == nullptr || ! kit->hasSample()) return;
            int slice = -1;
            float keySemis = 0.0f;
            if (gp.chromatic)
            {
                slice = gp.chromaticSlice;
                keySemis = (float) (note - gp.rootNote);
            }
            else
                slice = kit->sliceForPad (note - gp.rootNote);
            if (! juce::isPositiveAndBelow (slice, (int) kit->slices.size())) return;
            startVoice (slice, note, velocity, keySemis + extraSemis, gp);
        }

        /** Plays a slice directly (pad preview), independent of the key mapping. */
        void previewSlice (int slice, float velocity, const GlobalParams& gp)
        {
            if (kit == nullptr || ! juce::isPositiveAndBelow (slice, (int) kit->slices.size())) return;
            startVoice (slice, kPreviewNote, velocity, 0.0f, gp);
        }

        void noteOff (int note, const GlobalParams& gp)
        {
            for (auto& v : voices)
            {
                if (! v.active || v.note != note || v.released) continue;
                if (gp.gateMode || v.p.loop != LoopMode::Off || note == kPreviewNote)
                {
                    v.env.noteOff();
                    v.released = true;
                }
            }
        }

        void allNotesOff (bool hard)
        {
            for (auto& v : voices)
            {
                if (! v.active) continue;
                if (hard) kill (v);
                else { v.env.noteOff(); v.released = true; }
            }
        }

        void setPitchBend (float semis) noexcept { bendSemis = semis; }

        void render (juce::AudioBuffer<float>& out, int start, int num, const GlobalParams& gp)
        {
            const int nch = out.getNumChannels();
            if (num <= 0 || nch == 0) return;

            // filter coefficients (per block)
            const float fc = juce::jlimit (20.0f, (float) (sr * 0.45), gp.cutoffHz);
            const float g = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
            const float k = 2.0f - 1.95f * juce::jlimit (0.0f, 1.0f, gp.resonance);

            juce::ADSR::Parameters ap { gp.attack, gp.decay, gp.sustain, gp.release };
            bool any = false;
            for (int vi = 0; vi < kMaxVoices; ++vi)
            {
                auto& v = voices[(size_t) vi];
                if (! v.active) continue;
                any = true;
                v.env.setParameters (ap);
                renderVoice (v, out, start, num, gp, g, k);
                auto& info = infos[(size_t) vi];
                info.slice.store (v.active ? v.slice : -1);
                info.position.store (v.pos / v.bufScale);
                info.level.store (v.lastLevel);
            }
            for (int vi = 0; vi < kMaxVoices; ++vi)
                if (! voices[(size_t) vi].active) infos[(size_t) vi].slice.store (-1);
            anyActiveRecently = any;
            juce::ignoreUnused (nch);
        }

        const std::array<VoiceInfo, kMaxVoices>& getVoiceInfo() const noexcept { return infos; }

        int activeVoiceCount() const noexcept
        {
            int n = 0;
            for (auto& v : voices) n += v.active ? 1 : 0;
            return n;
        }

        static constexpr int kPreviewNote = 1000;

    private:
        struct Grain
        {
            bool on = false;
            double read = 0.0, inc = 0.0;
            int i = 0, len = 0;
            float gain = 1.0f;
        };

        struct Voice
        {
            bool active = false, released = false;
            int note = 0, slice = 0, choke = 0;
            uint64_t age = 0;
            KitPtr kit;
            const juce::AudioBuffer<float>* buf = nullptr;
            const Analysis* an = nullptr;
            SliceParams p;
            double bufScale = 1.0;     // buffer frames per source frame
            double k = 1.0;            // buffer frames per output sample
            double startB = 0.0, endB = 0.0, pos = 0.0;
            int dir = 1;
            bool psola = true, firstPass = true;
            double toNextGrain = 0.0;
            size_t markHint = 0;
            std::array<Grain, kMaxGrains> grains {};
            float keySemis = 0.0f, glideOffset = 0.0f, glideStep = 0.0f;
            float velGain = 1.0f, gainL = 1.0f, gainR = 1.0f;
            float fade = 1.0f, fadeStep = 0.0f;   // choke / steal fade
            float loopDip = 1.0f;
            double attackB = 1.0, releaseB = 1.0;
            juce::ADSR env;
            std::array<Svf, 2> svf {};
            float lastLevel = 0.0f;
            uint32_t rng = 1;
        };

        void kill (Voice& v)
        {
            v.active = false;
            v.kit.reset();
        }

        void startVoice (int slice, int note, float velocity, float keySemis, const GlobalParams& gp)
        {
            const auto& s = kit->slices[(size_t) slice];

            // choke group: cut voices of the same group quickly
            if (s.p.choke > 0)
                for (auto& v : voices)
                    if (v.active && v.choke == s.p.choke && v.fadeStep == 0.0f)
                        v.fadeStep = 1.0f / (float) (0.006 * sr);

            // polyphony limit: fade the oldest sounding voices
            int sounding = 0;
            for (auto& v : voices) if (v.active && v.fadeStep == 0.0f) ++sounding;
            while (sounding >= juce::jmax (1, gp.polyphony))
            {
                Voice* oldest = nullptr;
                for (auto& v : voices)
                    if (v.active && v.fadeStep == 0.0f && (oldest == nullptr || v.age < oldest->age)) oldest = &v;
                if (oldest == nullptr) break;
                oldest->fadeStep = 1.0f / (float) (0.004 * sr);
                --sounding;
            }

            Voice* v = nullptr;
            for (auto& c : voices) if (! c.active) { v = &c; break; }
            if (v == nullptr)
            {
                for (auto& c : voices) if (v == nullptr || c.age < v->age) v = &c;
                kill (*v);
            }

            // legato glide: start from the pitch of the voice that is still sounding
            const float totalPitch = s.p.pitchSemis + s.p.pitchCents * 0.01f + keySemis;
            bool legato = false;
            for (auto& c : voices) if (c.active && c.fadeStep >= 0.0f && &c != v && ! c.released) legato = true;

            v->active = true;
            v->released = false;
            v->note = note;
            v->slice = slice;
            v->choke = s.p.choke;
            v->age = ++ageCounter;
            v->kit = kit;
            v->p = s.p;
            v->an = kit->analysis.get();
            const bool usePlayback = kit->playback != nullptr && kit->playback->audio.getNumSamples() > 0;
            v->buf = usePlayback ? &kit->playback->audio : &kit->sample->audio;
            const double bufRate = usePlayback ? kit->playback->sampleRate : kit->sample->sampleRate;
            v->bufScale = bufRate / kit->sample->sampleRate;
            v->k = bufRate / sr;
            const double len = (double) s.length() * v->bufScale;
            const double s0 = (double) s.start * v->bufScale;
            v->startB = s0 + len * juce::jlimit (0.0f, 0.95f, s.p.trimStart);
            v->endB = s0 + len * (1.0 - juce::jlimit (0.0f, 0.95f, s.p.trimEnd));
            if (v->endB - v->startB < 32.0) v->endB = v->startB + 32.0;
            v->endB = std::min (v->endB, (double) v->buf->getNumSamples());
            v->dir = s.p.reverse ? -1 : 1;
            v->pos = v->dir > 0 ? v->startB : v->endB;
            v->psola = s.p.psola && v->an != nullptr && ! v->an->marks.empty();
            v->firstPass = true;
            v->toNextGrain = 0.0;
            v->markHint = 0;
            for (auto& gr : v->grains) gr.on = false;
            v->keySemis = keySemis;
            v->glideOffset = 0.0f;
            v->glideStep = 0.0f;
            if (legato && gp.glideMs > 0.5f)
            {
                v->glideOffset = lastPitch - totalPitch;
                v->glideStep = std::abs (v->glideOffset) / (float) (gp.glideMs * 0.001 * sr);
            }
            lastPitch = totalPitch;

            const float vel = juce::jlimit (0.0f, 1.0f, velocity);
            v->velGain = (1.0f - gp.velSens) + gp.velSens * vel * vel;
            const float pan = juce::jlimit (-1.0f, 1.0f, s.p.pan);
            const float gain = juce::Decibels::decibelsToGain (s.p.gainDb);
            v->gainL = gain * std::cos ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * juce::MathConstants<float>::sqrt2;
            v->gainR = gain * std::sin ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * juce::MathConstants<float>::sqrt2;
            v->fade = 1.0f;
            v->fadeStep = 0.0f;
            v->loopDip = 1.0f;
            v->attackB = std::max (0.0008, s.p.attackMs * 0.001) * bufRate;
            v->releaseB = std::max (0.0015, s.p.releaseMs * 0.001) * bufRate;
            for (auto& f : v->svf) f.reset();
            v->rng = 0x12345u + (uint32_t) v->age * 2654435761u;
            v->env.reset();
            v->env.setParameters ({ gp.attack, gp.decay, gp.sustain, gp.release });
            v->env.noteOn();
        }

        // ---------------------------------------------------------------------
        static inline float cubic (const float* x, int n, double pos) noexcept
        {
            const int i = (int) std::floor (pos);
            const float f = (float) (pos - i);
            auto s = [&] (int j) { return (j >= 0 && j < n) ? x[j] : 0.0f; };
            const float y0 = s (i - 1), y1 = s (i), y2 = s (i + 1), y3 = s (i + 2);
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * f + c2) * f + c1) * f + y1;
        }

        /** Soft mask that keeps grains from reading outside the trimmed region. */
        inline float regionMask (const Voice& v, double p) const noexcept
        {
            const double edge = 0.0012 * sr * v.k;
            const double a = juce::jlimit (0.0, 1.0, (p - v.startB) / edge), b = juce::jlimit (0.0, 1.0, (v.endB - p) / edge);
            return (float) (a * a * (3.0 - 2.0 * a) * b * b * (3.0 - 2.0 * b));
        }

        /** Fade-in/out across the slice, based on the analysis/read position. */
        inline float edgeFade (const Voice& v) const noexcept
        {
            const double d = v.dir > 0 ? v.pos - v.startB : v.endB - v.pos;
            const double r = (v.endB - v.startB) - d;
            // smoothstep ramps: no slope discontinuity where the fade ends
            auto ss = [] (double x) { x = juce::jlimit (0.0, 1.0, x); return (float) (x * x * (3.0 - 2.0 * x)); };
            float a = 1.0f;
            if (v.firstPass) a = ss (d / v.attackB);
            if (v.p.loop == LoopMode::Off) a *= ss (r / v.releaseB);
            return a;
        }

        void spawnGrain (Voice& v, float pitchRatio, float formantRatio)
        {
            const auto& an = *v.an;
            const double srcPos = v.pos / v.bufScale;
            // nearest mark (marks are sorted)
            const auto& m = an.marks;
            size_t lo = 0, hi = m.size();
            while (lo < hi) { const size_t mid = (lo + hi) / 2; if (m[mid] < srcPos) lo = mid + 1; else hi = mid; }
            size_t idx = std::min (lo, m.size() - 1);
            if (idx > 0 && std::abs (m[idx - 1] - srcPos) < std::abs (m[idx] - srcPos)) --idx;

            const bool voiced = an.markVoiced[idx] != 0;
            const double P = (double) an.markPeriod[idx] * v.bufScale;     // buffer frames
            double centre = m[idx] * v.bufScale;
            if (! voiced)
            {
                // noise has no period: take the grain right at the read position with a little jitter,
                // so stretched noise does not turn into a buzz of repeated grains
                v.rng = v.rng * 1664525u + 1013904223u;
                centre = v.pos + ((double) (v.rng >> 9) / 8388608.0 - 0.5) * P * 0.6;
            }

            const float fr = voiced ? formantRatio : 1.0f;
            const int len = juce::jmax (4, (int) std::round (2.0 * P / (v.k * fr)));
            for (auto& g : v.grains)
            {
                if (g.on) continue;
                g.on = true;
                g.i = 0;
                g.len = len;
                g.inc = v.dir * v.k * fr;
                g.read = centre - v.dir * P;
                // lowering the pitch spreads the same pulse energy over longer periods: compensate
                g.gain = (voiced && pitchRatio < 1.0f) ? 1.0f / std::sqrt (pitchRatio) : 1.0f;
                break;
            }
            v.toNextGrain += voiced ? P / (v.k * pitchRatio) : P / v.k;
        }

        void renderVoice (Voice& v, juce::AudioBuffer<float>& out, int start, int num, const GlobalParams& gp, float g, float k)
        {
            const float* src[2] = { v.buf->getReadPointer (0), v.buf->getReadPointer (juce::jmin (1, v.buf->getNumChannels() - 1)) };
            const int bufLen = v.buf->getNumSamples();
            float* dst[2] = { out.getWritePointer (0), out.getWritePointer (juce::jmin (1, out.getNumChannels() - 1)) };
            const bool stereoOut = out.getNumChannels() > 1;
            const float formantRatio = std::exp2 ((v.p.formant + gp.formantSemis) / 12.0f);
            const double stretch = juce::jlimit (0.25, 4.0, (double) v.p.stretch);
            const double loopDipStep = 1.0 / (0.003 * sr);
            float peak = 0.0f;

            for (int i = 0; i < num; ++i)
            {
                if (v.glideOffset != 0.0f)
                {
                    if (std::abs (v.glideOffset) <= v.glideStep) v.glideOffset = 0.0f;
                    else v.glideOffset -= std::copysign (v.glideStep, v.glideOffset);
                }
                const float semis = v.p.pitchSemis + v.p.pitchCents * 0.01f + gp.pitchSemis + v.keySemis + bendSemis + v.glideOffset;
                const float ratio = std::exp2 (semis / 12.0f);

                float l = 0.0f, r = 0.0f;
                bool finished = false;

                if (v.psola)
                {
                    v.toNextGrain -= 1.0;
                    bool running = v.dir > 0 ? v.pos < v.endB : v.pos > v.startB;
                    if (running)
                        while (v.toNextGrain <= 0.0) spawnGrain (v, ratio, formantRatio);

                    bool anyGrain = false;
                    for (auto& gr : v.grains)
                    {
                        if (! gr.on) continue;
                        anyGrain = true;
                        const float w = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) gr.i / (float) gr.len);
                        const float mask = regionMask (v, gr.read) * w * gr.gain;
                        l += cubic (src[0], bufLen, gr.read) * mask;
                        r += cubic (src[1], bufLen, gr.read) * mask;
                        gr.read += gr.inc;
                        if (++gr.i >= gr.len) gr.on = false;
                    }

                    v.pos += v.dir * v.k / stretch;
                    running = v.dir > 0 ? v.pos < v.endB : v.pos > v.startB;
                    if (! running) handleEnd (v, finished, anyGrain);
                }
                else
                {
                    const bool running = v.dir > 0 ? v.pos < v.endB : v.pos > v.startB;
                    if (running)
                    {
                        const float mask = regionMask (v, v.pos);
                        l = cubic (src[0], bufLen, v.pos) * mask;
                        r = cubic (src[1], bufLen, v.pos) * mask;
                        v.pos += v.dir * v.k * ratio;
                    }
                    else
                        handleEnd (v, finished, false);
                }

                if (finished) { kill (v); break; }

                // loop wrap dip recovery
                if (v.loopDip < 1.0f) v.loopDip = (float) std::min (1.0, v.loopDip + loopDipStep);

                float amp = v.env.getNextSample() * v.velGain * edgeFade (v) * v.fade * v.loopDip;
                if (v.fadeStep > 0.0f)
                {
                    v.fade -= v.fadeStep;
                    if (v.fade <= 0.0f) { kill (v); break; }
                }
                if (! v.env.isActive()) { kill (v); break; }

                l *= amp * v.gainL;
                r *= amp * v.gainR;
                if (gp.filterType > 0)
                {
                    l = v.svf[0].process (l, g, k, gp.filterType);
                    r = v.svf[1].process (r, g, k, gp.filterType);
                }
                if (stereoOut)
                {
                    dst[0][start + i] += l;
                    dst[1][start + i] += r;
                }
                else
                    dst[0][start + i] += 0.5f * (l + r);
                peak = std::max (peak, std::max (std::abs (l), std::abs (r)));
            }
            v.lastLevel = peak;
        }

        void handleEnd (Voice& v, bool& finished, bool grainsPending)
        {
            switch (v.p.loop)
            {
                case LoopMode::Forward:
                    v.pos = v.dir > 0 ? v.startB : v.endB;
                    v.firstPass = false;
                    if (! v.psola) v.loopDip = 0.0f;
                    break;
                case LoopMode::PingPong:
                    v.dir = -v.dir;
                    v.pos = v.dir > 0 ? v.startB : v.endB;
                    v.firstPass = false;
                    break;
                case LoopMode::Off:
                default:
                    if (! grainsPending) finished = true;
                    break;
            }
        }

        double sr = 44100.0;
        KitPtr kit;
        std::array<Voice, kMaxVoices> voices;
        std::array<VoiceInfo, kMaxVoices> infos;
        uint64_t ageCounter = 0;
        float bendSemis = 0.0f, lastPitch = 0.0f;
        bool anyActiveRecently = false;
    };
}
