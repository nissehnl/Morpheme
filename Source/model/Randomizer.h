#pragma once

#include "Kit.h"
#include "../dsp/Scales.h"
#include <random>

namespace morpheme
{
    enum class RandomCategory : int { Order = 0, Pitch, Reverse, Trim, Formant, Pan, Gain, Stretch, Gaps };
    inline constexpr int kNumRandomCategories = 9;
    inline constexpr const char* kRandomCategoryNames[kNumRandomCategories] =
        { "Order", "Pitch", "Reverse", "Length", "Formant", "Pan", "Gain", "Stretch", "Gaps" };

    struct RandomSettings
    {
        std::array<float, kNumRandomCategories> amount { 0.6f, 0.4f, 0.25f, 0.3f, 0.3f, 0.5f, 0.3f, 0.3f, 0.25f };
        std::array<bool, kNumRandomCategories> enabled { true, true, true, false, false, true, false, false, false };
        std::array<bool, kNumRandomCategories> locked {};   // category lock: never touched
        float intensity = 0.7f;
        int seed = 1;
        bool autoSeed = true;

        // pitch quantisation
        bool scaleLock = false;
        int key = 0, scale = 1;

        // rules
        bool noDoubleBreath = true;
        bool preferVowels = true;
        bool wordLike = false;
        std::array<float, 4> classWeight { 1.0f, 0.6f, 0.6f, 0.2f };   // Vowel, Fricative, Plosive, Breath
    };

    /** Bit mask of categories. */
    inline uint32_t categoryBit (RandomCategory c) { return 1u << (int) c; }

    //==========================================================================
    /**
        Deterministic randomisation of a kit. Same seed + settings + input = same result.
    */
    class Randomizer
    {
    public:
        /** Applies the categories in 'mask' to the kit (slices, key map, pattern). */
        static void apply (Kit& kit, const RandomSettings& rs, uint32_t mask, int selectedSliceOnly = -1)
        {
            std::mt19937 rng ((uint32_t) rs.seed * 2654435761u + 17u);
            const float I = juce::jlimit (0.0f, 1.0f, rs.intensity);
            auto amt = [&] (RandomCategory c) { return rs.amount[(size_t) c] * I; };
            auto active = [&] (RandomCategory c) { return (mask & categoryBit (c)) != 0 && ! rs.locked[(size_t) c]; };
            auto uni = [&] (float a, float b) { return std::uniform_real_distribution<float> (a, b) (rng); };
            auto chance = [&] (float p) { return uni (0.0f, 1.0f) < p; };

            for (int si = 0; si < (int) kit.slices.size(); ++si)
            {
                auto& s = kit.slices[(size_t) si];
                const bool target = selectedSliceOnly < 0 || selectedSliceOnly == si;
                // draw the same number of values for every slice so results stay stable
                const float rPitch = uni (-1.0f, 1.0f), rRev = uni (0.0f, 1.0f), rTs = uni (0.0f, 1.0f), rTe = uni (0.0f, 1.0f),
                            rForm = uni (-1.0f, 1.0f), rPan = uni (-1.0f, 1.0f), rGain = uni (-1.0f, 1.0f), rStr = uni (-1.0f, 1.0f);
                if (! target || s.cls == SliceClass::Silence) continue;
                auto free = [&] (uint32_t bit) { return (s.locks & bit) == 0; };

                if (active (RandomCategory::Pitch) && free (lockPitch))
                {
                    const float range = 12.0f * amt (RandomCategory::Pitch);
                    float semis = std::round (rPitch * range);
                    if (rs.scaleLock)
                        semis = (float) snapToScale ((int) semis, s.pitchHz, rs.key, rs.scale);
                    s.p.pitchSemis = juce::jlimit (-24.0f, 24.0f, semis);
                    s.p.pitchCents = 0.0f;
                }
                if (active (RandomCategory::Reverse) && free (lockReverse))
                    s.p.reverse = rRev < amt (RandomCategory::Reverse) * 0.8f;
                if (active (RandomCategory::Trim) && free (lockTrim))
                {
                    const float a = amt (RandomCategory::Trim);
                    s.p.trimStart = rTs * a * 0.35f;
                    s.p.trimEnd = rTe * a * 0.45f;
                }
                if (active (RandomCategory::Formant) && free (lockFormant))
                    s.p.formant = std::round (rForm * 7.0f * amt (RandomCategory::Formant) * 10.0f) / 10.0f;
                if (active (RandomCategory::Pan) && free (lockPan))
                    s.p.pan = rPan * amt (RandomCategory::Pan);
                if (active (RandomCategory::Gain) && free (lockGain))
                    s.p.gainDb = std::round (rGain * 9.0f * amt (RandomCategory::Gain) * 10.0f) / 10.0f;
                if (active (RandomCategory::Stretch) && free (lockStretch))
                    s.p.stretch = std::exp2 (rStr * 1.3f * amt (RandomCategory::Stretch));
            }

            if (active (RandomCategory::Order) && selectedSliceOnly < 0)
                shuffleOrder (kit, rs, amt (RandomCategory::Order), rng);

            if (active (RandomCategory::Gaps) && selectedSliceOnly < 0)
            {
                const float a = amt (RandomCategory::Gaps);
                for (int i = 0; i < kit.pattern.numSteps; ++i)
                {
                    auto& st = kit.pattern.steps[(size_t) i];
                    const bool strong = (i % 4) == 0;
                    if (chance (a * (strong ? 0.25f : 0.7f))) st.pad = -1;
                }
            }
            juce::ignoreUnused (chance);
        }

        /** Class-weighted pick of a pad (respecting rules); returns -1 if none possible. */
        static int pickPad (const Kit& kit, const RandomSettings& rs, std::mt19937& rng, int prevPad, int wantClass = -1)
        {
            std::vector<double> w ((size_t) kit.numPads(), 0.0);
            const SliceClass prevCls = slicePadClass (kit, prevPad);
            double total = 0.0;
            for (int p = 0; p < kit.numPads(); ++p)
            {
                const int si = kit.sliceForPad (p);
                if (si < 0) continue;
                const auto& s = kit.slices[(size_t) si];
                double wt = classWeight (rs, s.cls);
                if (rs.noDoubleBreath && s.cls == SliceClass::Breath && prevCls == SliceClass::Breath) wt = 0.0;
                if (wantClass >= 0 && (int) s.cls != wantClass) wt *= 0.05;
                if (rs.wordLike && prevPad >= 0)
                {
                    // consonant -> vowel -> consonant: favour slices whose onset continues the previous slice
                    const auto& ps = kit.slices[(size_t) kit.sliceForPad (prevPad)];
                    const bool prevEndsOpen = ps.cls == SliceClass::Voiced && ps.coda == SliceClass::Voiced;
                    const bool startsWithConsonant = s.cls != SliceClass::Voiced || s.onset != SliceClass::Voiced;
                    if (prevEndsOpen && startsWithConsonant) wt *= 2.5;
                    if (! prevEndsOpen && s.cls == SliceClass::Voiced && s.onset == SliceClass::Voiced) wt *= 2.0;
                    if (ps.cls != SliceClass::Voiced && s.cls != SliceClass::Voiced) wt *= 0.15;
                }
                w[(size_t) p] = wt;
                total += wt;
            }
            if (total <= 0.0) return -1;
            double r = std::uniform_real_distribution<double> (0.0, total) (rng);
            for (int p = 0; p < (int) w.size(); ++p)
            {
                r -= w[(size_t) p];
                if (r <= 0.0 && w[(size_t) p] > 0.0) return p;
            }
            for (int p = (int) w.size() - 1; p >= 0; --p) if (w[(size_t) p] > 0.0) return p;
            return -1;
        }

        static double classWeight (const RandomSettings& rs, SliceClass c)
        {
            switch (c)
            {
                case SliceClass::Voiced:    return rs.classWeight[0] * (rs.preferVowels ? 2.0 : 1.0) + 1.0e-3;
                case SliceClass::Fricative: return rs.classWeight[1] + 1.0e-3;
                case SliceClass::Plosive:   return rs.classWeight[2] + 1.0e-3;
                case SliceClass::Breath:    return rs.classWeight[3];
                default:                    return 0.0;
            }
        }

        static SliceClass slicePadClass (const Kit& kit, int pad)
        {
            const int si = kit.sliceForPad (pad);
            return si >= 0 ? kit.slices[(size_t) si].cls : SliceClass::Silence;
        }

        /** Nearest semitone offset that lands the slice's pitch (or the offset itself) in the scale. */
        static int snapToScale (int semis, float pitchHz, int key, int scale)
        {
            const auto mask = scaleMask (key, scale);
            // reference pitch class: the slice's own pitch if known, otherwise the offset relative to C
            const int base = pitchHz > 30.0f ? (int) std::lround (hzToMidi (pitchHz)) : 60;
            for (int d = 0; d <= 6; ++d)
            {
                for (int sgn : { 1, -1 })
                {
                    const int cand = semis + sgn * d;
                    if (maskHas (mask, base + cand)) return cand;
                }
            }
            return semis;
        }

    private:
        static void shuffleOrder (Kit& kit, const RandomSettings& rs, float amount, std::mt19937& rng)
        {
            const int n = kit.numPads();
            if (n < 2) return;
            // pads whose slice is order-locked stay where they are
            std::vector<int> movable;
            for (int p = 0; p < n; ++p)
            {
                const int si = kit.keyMap[(size_t) p];
                if (si < 0 || (kit.slices[(size_t) si].locks & lockOrder) == 0) movable.push_back (p);
            }
            std::vector<int> chosen;
            for (int p : movable)
                if (std::uniform_real_distribution<float> (0.0f, 1.0f) (rng) < std::max (0.15f, amount)) chosen.push_back (p);
            if (chosen.size() < 2) return;

            // the pool keeps the multiset of slices, re-drawn with class weights and rules (no repeats)
            std::vector<int> pool;
            for (int p : chosen) pool.push_back (kit.keyMap[(size_t) p]);
            int prevSlice = -1;
            for (int p : chosen)
            {
                std::vector<double> w (pool.size(), 0.0);
                double total = 0.0;
                for (size_t i = 0; i < pool.size(); ++i)
                {
                    if (pool[i] < 0) { w[i] = 0.05; total += w[i]; continue; }
                    const auto& s = kit.slices[(size_t) pool[i]];
                    double wt = 0.2 + classWeight (rs, s.cls);
                    if (rs.noDoubleBreath && prevSlice >= 0 && s.cls == SliceClass::Breath
                        && kit.slices[(size_t) prevSlice].cls == SliceClass::Breath) wt = 1.0e-4;
                    w[i] = wt;
                    total += wt;
                }
                double r = std::uniform_real_distribution<double> (0.0, total) (rng);
                size_t pick = 0;
                for (; pick + 1 < pool.size(); ++pick) { r -= w[pick]; if (r <= 0.0) break; }
                kit.keyMap[(size_t) p] = pool[pick];
                prevSlice = pool[pick];
                pool.erase (pool.begin() + (ptrdiff_t) pick);
            }
        }
    };

    //==========================================================================
    struct GeneratorSettings
    {
        float density = 0.6f;      // 0..1
        float repetition = 0.5f;   // 0..1
        float variation = 0.4f;    // 0..1
        float swing = 0.0f;        // 0..1
        int seed = 1;
        int length = 16;
        int rate = 2;
    };

    /**
        Builds a rhythmically plausible syllable pattern: metrically weighted onsets,
        vowels on strong beats, short consonant slices on off-beats, a motif that repeats
        with variations, and breaths only before phrase starts.
    */
    class PatternGenerator
    {
    public:
        static void generate (Kit& kit, const RandomSettings& rs, const GeneratorSettings& gs)
        {
            std::mt19937 rng ((uint32_t) gs.seed * 747796405u + 2891336453u);
            auto uni = [&] { return std::uniform_real_distribution<float> (0.0f, 1.0f) (rng); };
            auto& pat = kit.pattern;
            pat.numSteps = juce::jlimit (8, Pattern::kMaxSteps, gs.length);
            pat.rate = juce::jlimit (0, kNumRates - 1, gs.rate);
            pat.swing = gs.swing;
            for (auto& s : pat.steps) s = Step {};
            if (kit.numPads() == 0) return;

            const bool triplet = pat.rate == 4;
            const int beat = triplet ? 3 : 4;   // steps per metrical group
            auto metric = [&] (int i)
            {
                if (i % (beat * 4) == 0) return 1.0f;
                if (i % (beat * 2) == 0) return 0.85f;
                if (i % beat == 0) return 0.7f;
                if (! triplet && i % 2 == 0) return 0.45f;
                return 0.25f;
            };

            // motif length: 4 or 8 steps (or the whole pattern for low repetition)
            const int motifLen = gs.repetition > 0.66f ? beat : (gs.repetition > 0.33f ? beat * 2 : pat.numSteps);
            std::vector<Step> motif ((size_t) motifLen);
            int prevPad = -1;
            for (int i = 0; i < motifLen; ++i)
            {
                const float m = metric (i);
                const float p = juce::jlimit (0.0f, 1.0f, gs.density * (0.35f + 0.9f * m));
                if (uni() >= p) continue;
                const int want = m >= 0.7f ? (int) SliceClass::Voiced : (uni() < 0.5f ? (int) SliceClass::Plosive : -1);
                const int pad = Randomizer::pickPad (kit, rs, rng, prevPad, want);
                if (pad < 0) continue;
                Step st;
                st.pad = pad;
                st.velocity = juce::jlimit (0.2f, 1.0f, 0.55f + 0.4f * m + 0.1f * (uni() - 0.5f));
                st.gate = m >= 0.7f ? 1.0f + uni() * gs.density : 0.6f + 0.3f * uni();
                motif[(size_t) i] = st;
                prevPad = pad;
            }
            if (std::all_of (motif.begin(), motif.end(), [] (const Step& s) { return s.pad < 0; }))
            {
                const int pad = Randomizer::pickPad (kit, rs, rng, -1, (int) SliceClass::Voiced);
                motif[0].pad = pad;
                motif[0].velocity = 0.9f;
            }

            prevPad = -1;
            for (int i = 0; i < pat.numSteps; ++i)
            {
                Step st = motif[(size_t) (i % motifLen)];
                const int rep = i / motifLen;
                if (rep > 0 && uni() < gs.variation * 0.6f)
                {
                    // variation: re-pick, drop or add a hit
                    const float m = metric (i);
                    if (st.pad >= 0 && uni() < 0.35f) st.pad = -1;
                    else if (uni() < gs.density * (0.3f + m))
                    {
                        st.pad = Randomizer::pickPad (kit, rs, rng, prevPad, m >= 0.7f ? (int) SliceClass::Voiced : -1);
                        st.velocity = 0.5f + 0.4f * m;
                        st.gate = 0.8f;
                    }
                }
                if (st.pad >= 0 && rs.noDoubleBreath && prevPad >= 0
                    && Randomizer::slicePadClass (kit, st.pad) == SliceClass::Breath
                    && Randomizer::slicePadClass (kit, prevPad) == SliceClass::Breath)
                    st.pad = -1;
                // last step of the pattern: room for a breath before the downbeat
                if (i == pat.numSteps - 1 && st.pad < 0 && uni() < 0.3f)
                    st.pad = Randomizer::pickPad (kit, rs, rng, prevPad, (int) SliceClass::Breath);
                pat.steps[(size_t) i] = st;
                if (st.pad >= 0) prevPad = st.pad;
            }
        }
    };
}
