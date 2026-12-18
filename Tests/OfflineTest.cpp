// Offline test suite for Morpheme's DSP core.
//
//   1. Slicing accuracy on synthetic syllable sequences (known boundaries)
//   2. Slicing accuracy on labelled speech (Windows TTS with phoneme timings, Tests/make_tts.ps1)
//   3. Click-free playback (all slices, both playback modes, reverse, trims)
//   4. Pitch accuracy (resample + formant-preserving modes)
//   5. Level consistency of the formant-preserving mode
//   6. CPU load (16 voices)
//   7. Randomizer determinism + locks
//
// Usage: MorphemeOfflineTest [dataDir] [outDir]
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include "dsp/Analyzer.h"
#include "dsp/Sampler.h"
#include "dsp/YinDetector.h"
#include "model/Randomizer.h"
#include <iostream>
#include <random>

using namespace juce;
using namespace morpheme;

namespace
{
    int failures = 0;
    void check (bool ok, const String& what)
    {
        std::cout << (ok ? "  [pass] " : "  [FAIL] ") << what << std::endl;
        if (! ok) ++failures;
    }

    struct Score { int tp = 0, fp = 0, fn = 0; double absErr = 0.0; };

    Score match (const std::vector<double>& truth, const std::vector<double>& found, double tol)
    {
        Score s;
        std::vector<bool> used (found.size(), false);
        for (double t : truth)
        {
            int best = -1;
            double bd = tol;
            for (size_t i = 0; i < found.size(); ++i)
                if (! used[i] && std::abs (found[i] - t) <= bd) { bd = std::abs (found[i] - t); best = (int) i; }
            if (best >= 0) { used[(size_t) best] = true; ++s.tp; s.absErr += bd; }
            else ++s.fn;
        }
        for (bool u : used) if (! u) ++s.fp;
        return s;
    }

    void add (Score& a, const Score& b) { a.tp += b.tp; a.fp += b.fp; a.fn += b.fn; a.absErr += b.absErr; }
    double precision (const Score& s) { return s.tp + s.fp > 0 ? (double) s.tp / (s.tp + s.fp) : 0.0; }
    double recall (const Score& s) { return s.tp + s.fn > 0 ? (double) s.tp / (s.tp + s.fn) : 0.0; }
    double f1 (const Score& s) { const double p = precision (s), r = recall (s); return p + r > 0 ? 2 * p * r / (p + r) : 0.0; }

    String fmt (const Score& s)
    {
        return "P " + String (precision (s) * 100.0, 1) + "%  R " + String (recall (s) * 100.0, 1) + "%  F1 "
             + String (f1 (s) * 100.0, 1) + "%  mean offset " + String (s.tp > 0 ? s.absErr / s.tp * 1000.0 : 0.0, 1) + " ms";
    }

    /** Starts (seconds) of the non-silent slices. */
    std::vector<double> sliceStarts (const std::vector<Slice>& slices, double rate)
    {
        std::vector<double> v;
        for (auto& s : slices)
            if (s.cls != SliceClass::Silence) v.push_back ((double) s.start / rate);
        return v;
    }

    //==========================================================================
    // Synthetic speech
    struct Resonator
    {
        double a1 = 0, a2 = 0, b0 = 0, y1 = 0, y2 = 0;
        void set (double f, double bw, double sr)
        {
            const double r = std::exp (-MathConstants<double>::pi * bw / sr);
            a1 = 2 * r * std::cos (2 * MathConstants<double>::pi * f / sr);
            a2 = -r * r;
            b0 = 1 - r;
        }
        float process (float x) { const double y = b0 * x + a1 * y1 + a2 * y2; y2 = y1; y1 = y; return (float) y; }
    };

    struct SynthSpeech
    {
        std::vector<float> audio;
        std::vector<double> syllableStarts;
        std::vector<std::pair<double, double>> breaths;
        double rate = 44100.0;
    };

    SynthSpeech makeSyntheticSpeech (uint32_t seed, double rate)
    {
        SynthSpeech out;
        out.rate = rate;
        std::mt19937 rng (seed);
        auto uni = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
        auto& a = out.audio;
        const double formants[5][3] = { { 800, 1200, 2500 }, { 450, 1900, 2600 }, { 300, 2300, 3000 }, { 500, 850, 2500 }, { 330, 800, 2300 } };
        double phase = 0.0;
        std::normal_distribution<float> noise (0.0f, 1.0f);

        auto silence = [&] (double sec) { a.insert (a.end(), (size_t) (sec * rate), 0.0f); };
        auto noiseBurst = [&] (double sec, double lo, double hi, float amp, double fadeMs)
        {
            Resonator r1; r1.set ((lo + hi) * 0.5, hi - lo, rate);
            const int n = (int) (sec * rate);
            const int fade = (int) (fadeMs * 0.001 * rate);
            for (int i = 0; i < n; ++i)
            {
                float env = 1.0f;
                if (i < fade) env = (float) i / fade;
                if (n - i < fade) env = std::min (env, (float) (n - i) / fade);
                a.push_back (amp * env * r1.process (noise (rng)) * 3.0f);
            }
        };
        auto voiced = [&] (double sec, const double* f, double f0a, double f0b, float amp, double attackMs, double releaseMs, double lowpass)
        {
            Resonator r[3];
            for (int k = 0; k < 3; ++k) r[k].set (f[k], 70.0 + 30.0 * k, rate);
            Resonator lp; lp.set (lowpass, lowpass * 0.8, rate);
            const int n = (int) (sec * rate);
            const int att = (int) (attackMs * 0.001 * rate), rel = (int) (releaseMs * 0.001 * rate);
            for (int i = 0; i < n; ++i)
            {
                const double f0 = f0a + (f0b - f0a) * i / n;
                phase += f0 / rate;
                // band-limited glottal-ish source
                float src = 0.0f;
                for (int h = 1; h * f0 < rate * 0.45 && h < 40; ++h)
                    src += (float) (std::sin (2 * MathConstants<double>::pi * phase * h) / std::pow (h, 1.3));
                float y = r[0].process (src) + 0.5f * r[1].process (src) + 0.25f * r[2].process (src);
                if (lowpass < 1000.0) y = lp.process (y) * 2.0f;
                float env = 1.0f;
                if (i < att) env = (float) i / att;
                if (n - i < rel) env = std::min (env, (float) (n - i) / rel);
                a.push_back (amp * env * y);
            }
        };

        silence (0.3);
        const int phrases = 5;
        for (int p = 0; p < phrases; ++p)
        {
            const int syl = 3 + (int) (rng() % 4);
            double f0 = uni (150, 210);
            for (int s = 0; s < syl; ++s)
            {
                const int onset = (int) (rng() % 4); // 0 none, 1 plosive, 2 fricative, 3 nasal
                const int v = (int) (rng() % 5);
                const double f0b = f0 * uni (0.9, 0.98);
                if (onset == 1)
                {
                    silence (uni (0.035, 0.06));
                    out.syllableStarts.push_back ((double) a.size() / rate);
                    noiseBurst (uni (0.008, 0.015), 1800, 4200, 0.25f, 1.0);
                    noiseBurst (0.012, 1000, 3000, 0.06f, 3.0);
                }
                else if (onset == 2)
                {
                    out.syllableStarts.push_back ((double) a.size() / rate);
                    const bool sh = rng() % 2;
                    noiseBurst (uni (0.07, 0.12), sh ? 2500 : 4500, sh ? 4500 : 8000, 0.12f, 10.0);
                }
                else if (onset == 3)
                {
                    out.syllableStarts.push_back ((double) a.size() / rate);
                    const double nf[3] = { 250, 1200, 2300 };
                    voiced (uni (0.05, 0.08), nf, f0, f0, 0.25f, 8.0, 0.5, 400.0);
                }
                else
                {
                    out.syllableStarts.push_back ((double) a.size() / rate);
                }
                voiced (uni (0.12, 0.22), formants[v], f0, f0b, 1.0f, onset == 0 ? 15.0 : 5.0, 25.0, 5000.0);
                f0 = f0b;
                if (onset == 0 && s + 1 < syl) silence (0.02);   // vowel-vowel needs a dip
            }
            const bool breath = p + 1 < phrases && (rng() % 2) == 0;
            silence (uni (0.25, 0.4));
            if (breath)
            {
                const double t0 = (double) a.size() / rate;
                noiseBurst (uni (0.25, 0.4), 500, 2500, 0.035f, 60.0);
                out.breaths.push_back ({ t0, (double) a.size() / rate });
                out.syllableStarts.push_back (t0);
                silence (0.2);
            }
        }
        silence (0.3);
        float pk = 0.0f;
        for (float x : a) pk = std::max (pk, std::abs (x));
        for (float& x : a) x *= 0.7f / pk;
        return out;
    }

    std::shared_ptr<SampleData> toSample (const std::vector<float>& x, double rate, int channels = 1)
    {
        auto sd = std::make_shared<SampleData>();
        sd->audio.setSize (channels, (int) x.size());
        for (int c = 0; c < channels; ++c) sd->audio.copyFrom (c, 0, x.data(), (int) x.size());
        sd->sampleRate = rate;
        sd->name = "test";
        return sd;
    }

    std::shared_ptr<SampleData> loadWav (const File& f)
    {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return nullptr;
        auto sd = std::make_shared<SampleData>();
        sd->audio.setSize ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&sd->audio, 0, (int) r->lengthInSamples, 0, true, true);
        sd->sampleRate = r->sampleRate;
        sd->name = f.getFileNameWithoutExtension();
        return sd;
    }

    void writeWav (const File& f, const AudioBuffer<float>& b, double rate)
    {
        f.deleteFile();
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), rate, (unsigned) b.getNumChannels(), 24, {}, 0));
        if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    //==========================================================================
    // TTS ground truth: syllable starts from SAPI phone ids
    bool isVowel (int id) { return (id >= 10 && id <= 16) || id == 21 || id == 22 || id == 23 || id == 27 || id == 28 || id == 35 || id == 36 || id == 43 || id == 44; }

    bool legalOnset (const std::vector<int>& c)
    {
        // SAPI ids: b17 ch18 d19 dh20 f24 g25 h26 jh29 k30 l31 m32 n33 ng34 p37 r38 s39 sh40 t41 th42 v45 w46 y47 z48 zh49
        auto in = [] (int x, std::initializer_list<int> set) { return std::find (set.begin(), set.end(), x) != set.end(); };
        const auto obstruent = { 17, 19, 25, 30, 37, 41, 24, 42, 40, 45 };
        const auto approx = { 31, 38, 46, 47 };
        if (c.size() == 1) return c[0] != 34;
        if (c.size() == 2)
        {
            if (in (c[0], obstruent) && in (c[1], approx))
                return ! ((c[0] == 41 || c[0] == 19 || c[0] == 42) && c[1] == 31);
            if (c[0] == 39 && in (c[1], { 37, 41, 30, 32, 33, 31, 46, 24 })) return true;
            return false;
        }
        if (c.size() == 3)
            return c[0] == 39 && in (c[1], { 37, 41, 30 }) && in (c[2], approx);
        return false;
    }

    std::vector<double> ttsSyllableStarts (const File& phn)
    {
        struct Ph { double t, d; int id; };
        std::vector<Ph> ph;
        StringArray lines;
        phn.readLines (lines);
        for (auto& l : lines)
        {
            auto f = StringArray::fromTokens (l.retainCharacters ("0123456789,"), ",", "");
            if (f.size() < 3) continue;
            const int id = f[2].getIntValue();
            if (id < 7 || id == 8 || id == 9) continue;   // markers
            ph.push_back ({ f[0].getIntValue() * 0.001, f[1].getIntValue() * 0.001, id });
        }
        std::sort (ph.begin(), ph.end(), [] (const Ph& a, const Ph& b) { return a.t < b.t; });
        std::vector<double> starts;
        int lastVowel = -1;   // index of previous vowel in the current phrase
        int phraseStart = -1;
        for (int i = 0; i < (int) ph.size(); ++i)
        {
            if (ph[(size_t) i].id == 7) { lastVowel = -1; phraseStart = -1; continue; }
            if (phraseStart < 0) phraseStart = i;
            if (! isVowel (ph[(size_t) i].id)) continue;
            if (lastVowel < 0) starts.push_back (ph[(size_t) phraseStart].t);
            else
            {
                // maximal onset: the longest legal English onset before the vowel starts the syllable
                int first = i;
                for (int k = lastVowel + 1; k < i; ++k)
                {
                    std::vector<int> cl;
                    for (int q = k; q < i; ++q) cl.push_back (ph[(size_t) q].id);
                    if (legalOnset (cl)) { first = k; break; }
                }
                starts.push_back (ph[(size_t) first].t);
            }
            lastVowel = i;
        }
        return starts;
    }

    //==========================================================================
    KitPtr makeKit (std::shared_ptr<SampleData> sd, SliceSettings st = {})
    {
        auto k = std::make_shared<Kit>();
        k->sample = sd;
        k->analysis = analyseAudio (sd->audio, sd->sampleRate);
        k->settings = st;
        k->slices = segment (*k->analysis, *sd, st, 120.0);
        k->rebuildKeyMap();
        return k;
    }

    /** Renders one slice; returns the output. */
    AudioBuffer<float> renderSlice (const KitPtr& kit, int slice, double sr, const GlobalParams& gp, int maxSamples = 0)
    {
        SamplerEngine eng;
        eng.prepare (sr, 512);
        eng.setKit (kit);
        eng.previewSlice (slice, 1.0f, gp);
        const int maxLen = maxSamples > 0 ? maxSamples : (int) (sr * 20.0);
        AudioBuffer<float> out (2, maxLen);
        out.clear();
        int pos = 0;
        while (pos < maxLen && eng.activeVoiceCount() > 0)
        {
            const int n = std::min (512, maxLen - pos);
            eng.render (out, pos, n, gp);
            pos += n;
        }
        out.setSize (2, std::max (1, pos), true);
        return out;
    }

    /** Discontinuities at the slice edges relative to the signal's typical curvature: detects clicks. */
    float clickScore (const AudioBuffer<float>& b)
    {
        float worst = 0.0f;
        for (int c = 0; c < b.getNumChannels(); ++c)
        {
            const float* x = b.getReadPointer (c);
            const int n = b.getNumSamples();
            if (n < 8) continue;
            // second difference highlights discontinuities
            std::vector<float> d2;
            for (int i = 1; i + 1 < n; ++i) d2.push_back (std::abs (x[i + 1] - 2 * x[i] + x[i - 1]));
            // edges: first and last sample must be near zero
            worst = std::max ({ worst, std::abs (x[0]) * 20.0f, std::abs (x[n - 1]) * 20.0f });
            std::vector<float> sorted = d2;
            std::nth_element (sorted.begin(), sorted.begin() + (ptrdiff_t) (sorted.size() * 99 / 100), sorted.end());
            const float p99 = std::max (1.0e-4f, sorted[sorted.size() * 99 / 100]);
            // slice edges: the first and last 3 ms (where cuts, trims and fades act)
            const int edge = std::min ((int) d2.size() / 2, 144);
            for (int i = 0; i < edge; ++i)
                worst = std::max ({ worst, d2[(size_t) i] / (p99 * 8.0f), d2[d2.size() - 1 - (size_t) i] / (p99 * 8.0f) });
        }
        return worst;
    }

    float measurePitch (const AudioBuffer<float>& b, double sr)
    {
        // median YIN pitch over the middle of the rendered slice
        YinDetector yin;
        const int maxLag = (int) (sr / 60.0);
        yin.prepare (maxLag);
        std::vector<float> est;
        const float* x = b.getReadPointer (0);
        const int win = (int) (sr * 0.03);
        for (int start = b.getNumSamples() / 4; start + win + maxLag < b.getNumSamples() * 3 / 4; start += win / 2)
        {
            auto r = yin.analyse (x + start, std::min (win, maxLag), (int) (sr / 1000.0), maxLag, 0.12f);
            if (r.periodSamples > 0 && r.aperiodicity < 0.2f) est.push_back ((float) (sr / r.periodSamples));
        }
        if (est.empty()) return 0.0f;
        std::nth_element (est.begin(), est.begin() + (ptrdiff_t) (est.size() / 2), est.end());
        return est[est.size() / 2];
    }

    float rms (const AudioBuffer<float>& b)
    {
        double s = 0;
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < b.getNumSamples(); ++i) s += (double) b.getSample (c, i) * b.getSample (c, i);
        return (float) std::sqrt (s / std::max (1, b.getNumSamples() * b.getNumChannels()));
    }
}

//==============================================================================
int main (int argc, char** argv)
{
    if (argc > 2 && String (argv[1]) == "--slice")
    {
        // diagnostics: print the slices of a file
        auto sd = loadWav (File (argv[2]));
        if (sd == nullptr) { std::cout << "cannot read file" << std::endl; return 1; }
        SliceSettings st;
        if (argc > 3) st.mode = (SliceMode) String (argv[3]).getIntValue();
        if (argc > 4) st.sensitivity = String (argv[4]).getFloatValue();
        auto an = analyseAudio (sd->audio, sd->sampleRate);
        auto sl = segment (*an, *sd, st, 120.0);
        std::cout << "floor " << an->floorDb << " peak " << an->peakDb << " silence " << an->silenceDb << "  slices " << sl.size() << std::endl;
        for (size_t i = 0; i < sl.size(); ++i)
            std::cout << String ((int) i + 1).paddedLeft (' ', 3) << "  " << String (sl[i].start / sd->sampleRate, 3) << " - " << String (sl[i].end / sd->sampleRate, 3)
                      << "  " << String (kClassNames[(int) sl[i].cls]).paddedRight (' ', 9) << " " << String (sl[i].levelDb, 1) << " dB  " << String (sl[i].pitchHz, 0) << " Hz" << std::endl;
        const double t0 = SystemStats::getEnvironmentVariable ("MORPHEME_T0", "0").getDoubleValue();
        const double t1 = SystemStats::getEnvironmentVariable ("MORPHEME_T1", "0").getDoubleValue();
        for (int fi = (int) (t0 / 0.005); fi < (int) (t1 / 0.005) && fi < (int) an->frames.size(); ++fi)
        {
            const auto& x = an->frames[(size_t) fi];
            std::cout << "    " << String (fi * 0.005, 3) << " rms " << String (x.rmsDb, 1) << " son " << String (x.sonDb, 1)
                      << " hi " << String (x.highDb, 1) << " f0 " << String (x.pitchHz, 0) << (x.voiced ? " V" : "") << (x.silent ? " S" : "") << std::endl;
        }
        return 0;
    }

    const File dataDir = argc > 1 ? File (argv[1]) : File::getCurrentWorkingDirectory().getChildFile ("Tests/data");
    const File outDir = argc > 2 ? File (argv[2]) : File::getCurrentWorkingDirectory().getChildFile ("test-out");
    outDir.createDirectory();
    const double sr = 44100.0;

    //--------------------------------------------------------------------------
    std::cout << "\n1. Syllable detection, synthetic speech (tolerance 50 ms)" << std::endl;
    {
        Score total;
        int breathHit = 0, breathTotal = 0;
        for (uint32_t seed = 1; seed <= 12; ++seed)
        {
            auto sp = makeSyntheticSpeech (seed, sr);
            auto sd = toSample (sp.audio, sr);
            auto kit = makeKit (sd);
            auto sc = match (sp.syllableStarts, sliceStarts (kit->slices, sr), 0.05);
            add (total, sc);
            for (auto [b0, b1] : sp.breaths)
            {
                ++breathTotal;
                for (auto& s : kit->slices)
                {
                    const double a = s.start / sr, e = s.end / sr;
                    if (a < b1 && e > b0 && std::min (e, b1) - std::max (a, b0) > 0.5 * (b1 - b0) && s.cls == SliceClass::Breath) { ++breathHit; break; }
                }
            }
            if (SystemStats::getEnvironmentVariable ("MORPHEME_DEBUG", {}) == "syn" + String ((int) seed))
            {
                String t, d, b;
                for (double x : sp.syllableStarts) t << String (x, 3) << " ";
                for (auto [b0, b1] : sp.breaths) b << String (b0, 3) << "-" << String (b1, 3) << " ";
                for (auto& s : kit->slices) d << String (s.start / sr, 3) << kClassShort[(int) s.cls] << " ";
                std::cout << "    truth: " << t << "\n    breaths: " << b << "\n    found: " << d << std::endl;
            }
            if (seed == 1 || SystemStats::getEnvironmentVariable ("MORPHEME_DEBUG", {}) == "syn" + String ((int) seed))
            {
                AudioBuffer<float> b (1, (int) sp.audio.size());
                b.copyFrom (0, 0, sp.audio.data(), (int) sp.audio.size());
                writeWav (outDir.getChildFile (seed == 1 ? "synthetic_speech.wav" : "synthetic_" + String ((int) seed) + ".wav"), b, sr);
            }
        }
        std::cout << "  " << fmt (total) << std::endl;
        std::cout << "  breaths classified: " << breathHit << "/" << breathTotal << std::endl;
        check (f1 (total) >= 0.85, "synthetic syllable F1 >= 85%");
        check (breathTotal == 0 || breathHit * 10 >= breathTotal * 7, "breaths recognised >= 70%");
    }

    //--------------------------------------------------------------------------
    std::cout << "\n2. Syllable detection, labelled speech (Windows TTS, tolerance 50 ms)" << std::endl;
    {
        auto files = dataDir.findChildFiles (File::findFiles, false, "tts_*.wav");
        files.sort();
        Score total, total80;
        for (auto& f : files)
        {
            auto sd = loadWav (f);
            if (sd == nullptr) continue;
            auto truth = ttsSyllableStarts (f.withFileExtension (".phn"));
            auto kit = makeKit (sd);
            auto found = sliceStarts (kit->slices, sd->sampleRate);
            auto sc = match (truth, found, 0.05);
            add (total, sc);
            add (total80, match (truth, found, 0.08));
            if (SystemStats::getEnvironmentVariable ("MORPHEME_DEBUG", {}) == f.getFileNameWithoutExtension())
            {
                String t, d;
                for (double x : truth) t << String (x, 3) << " ";
                for (auto& s : kit->slices) d << String (s.start / sd->sampleRate, 3) << kClassShort[(int) s.cls] << " ";
                std::cout << "    truth: " << t << "\n    found: " << d << std::endl;
                const double t0 = SystemStats::getEnvironmentVariable ("MORPHEME_T0", "0").getDoubleValue();
                const double t1 = SystemStats::getEnvironmentVariable ("MORPHEME_T1", "0").getDoubleValue();
                for (int fi = (int) (t0 / 0.005); fi < (int) (t1 / 0.005) && fi < (int) kit->analysis->frames.size(); ++fi)
                {
                    const auto& x = kit->analysis->frames[(size_t) fi];
                    std::cout << "    " << String (fi * 0.005, 3) << " rms " << String (x.rmsDb, 1) << " son " << String (x.sonDb, 1)
                              << " hi " << String (x.highDb, 1) << " ap " << String (x.aperiodicity, 2) << " f0 " << String (x.pitchHz, 0)
                              << " cen " << String (x.centroid, 0) << " flux " << String (x.flux, 1) << (x.voiced ? " V" : "") << (x.silent ? " S" : "") << std::endl;
                }
            }
            std::cout << "  " << f.getFileName() << ": truth " << truth.size() << ", found " << found.size() << "  " << fmt (sc) << std::endl;
        }
        if (files.isEmpty()) std::cout << "  (no data: run Tests/make_tts.ps1)" << std::endl;
        else
        {
            std::cout << "  total (50 ms): " << fmt (total) << std::endl;
            std::cout << "  total (80 ms): " << fmt (total80) << std::endl;
            check (f1 (total) >= 0.75, "speech syllable F1 >= 75% (50 ms)");
        }
    }

    //--------------------------------------------------------------------------
    std::cout << "\n3. Other slicing modes (synthetic speech)" << std::endl;
    {
        auto sp = makeSyntheticSpeech (3, sr);
        auto sd = toSample (sp.audio, sr);
        auto an = analyseAudio (sd->audio, sr);
        for (int m = 0; m < kNumModes; ++m)
        {
            SliceSettings st;
            st.mode = (SliceMode) m;
            auto sl = segment (*an, *sd, st, 120.0);
            int counts[kNumClasses] {};
            bool contiguous = sl.front().start == 0 && sl.back().end == sd->audio.getNumSamples();
            for (size_t i = 0; i < sl.size(); ++i)
            {
                ++counts[(int) sl[i].cls];
                if (i > 0 && sl[i].start != sl[i - 1].end) contiguous = false;
            }
            String c;
            for (int k = 0; k < kNumClasses; ++k) c << kClassShort[k] << counts[k] << " ";
            std::cout << "  " << String (kModeNames[m]).paddedRight (' ', 11) << String ((int) sl.size()).paddedLeft (' ', 4) << " slices  " << c << std::endl;
            check (contiguous, String (kModeNames[m]) + ": slices tile the sample");
        }
        // sensitivity must be monotonic in the number of slices
        SliceSettings lo, hi;
        lo.sensitivity = 0.1f; hi.sensitivity = 0.9f; lo.mode = hi.mode = SliceMode::Transients;
        check (segment (*an, *sd, lo, 120.0).size() <= segment (*an, *sd, hi, 120.0).size(), "higher sensitivity gives more cuts");
    }

    //--------------------------------------------------------------------------
    std::cout << "\n4. Click-free playback (every slice, both modes, reverse, trims, 48 kHz host)" << std::endl;
    {
        auto sp = makeSyntheticSpeech (5, sr);
        auto sd = toSample (sp.audio, sr, 2);
        auto base = makeKit (sd);
        GlobalParams gp;
        gp.attack = 0.0f; gp.release = 0.005f; gp.velSens = 0.0f;
        float worst = 0.0f;
        String worstWhat;
        int rendered = 0;
        for (int variant = 0; variant < 6; ++variant)
        {
            auto k = std::make_shared<Kit> (*base);
            for (auto& s : k->slices)
            {
                s.p.psola = variant % 2 == 0;
                s.p.reverse = variant >= 2 && variant < 4;
                if (variant >= 4) { s.p.trimStart = 0.13f; s.p.trimEnd = 0.21f; s.p.pitchSemis = variant == 4 ? 5.0f : -7.0f; s.p.stretch = 1.4f; }
                s.p.attackMs = 0.0f;   // the engine still applies its minimum anti-click fades
                s.p.releaseMs = 0.0f;
            }
            for (int i = 0; i < (int) k->slices.size(); ++i)
            {
                if (k->slices[(size_t) i].cls == SliceClass::Silence) continue;
                auto out = renderSlice (k, i, 48000.0, gp);
                const float c = clickScore (out);
                ++rendered;
                if (c > worst)
                {
                    worst = c; worstWhat = "variant " + String (variant) + " slice " + String (i);
                    writeWav (outDir.getChildFile ("click_worst.wav"), out, 48000.0);
                }
            }
        }
        std::cout << "  " << rendered << " renders, worst discontinuity score " << String (worst, 2) << " (" << worstWhat << ")" << std::endl;
        check (worst < 1.0f, "no clicks at slice edges (score < 1)");
    }

    //--------------------------------------------------------------------------
    std::cout << "\n5. Pitch accuracy" << std::endl;
    {
        // a steady synthetic vowel at 150 Hz
        std::vector<float> v;
        {
            const double f[3] = { 700, 1200, 2500 };
            Resonator r[3];
            for (int k = 0; k < 3; ++k) r[k].set (f[k], 80, sr);
            double ph = 0;
            for (int i = 0; i < (int) (sr * 1.2); ++i)
            {
                ph += 150.0 / sr;
                float src = 0;
                for (int h = 1; h < 60 && h * 150 < sr * 0.45; ++h) src += (float) (std::sin (2 * MathConstants<double>::pi * ph * h) / std::pow (h, 1.2));
                v.push_back (0.3f * (r[0].process (src) + 0.5f * r[1].process (src) + 0.25f * r[2].process (src)));
            }
            const float pk = *std::max_element (v.begin(), v.end());
            for (auto& x : v) x *= 0.5f / pk;
        }
        auto sd = toSample (v, sr);
        auto k0 = std::make_shared<Kit>();
        k0->sample = sd;
        k0->analysis = analyseAudio (sd->audio, sr);
        Slice s; s.start = 0; s.end = (int64_t) v.size();
        k0->slices = { s };
        k0->rebuildKeyMap();
        GlobalParams gp;
        gp.velSens = 0.0f;
        const float ref = measurePitch (renderSlice (k0, 0, sr, gp), sr);
        std::cout << "  unshifted: " << String (ref, 2) << " Hz" << std::endl;
        float worstCents = 0.0f;
        float worstLevel = 0.0f;
        const float refRms = rms (renderSlice (k0, 0, sr, gp));
        for (int mode = 0; mode < 2; ++mode)
        {
            for (int semis : { -12, -7, -3, 4, 7, 12 })
            {
                auto k = std::make_shared<Kit> (*k0);
                k->slices[0].p.psola = mode == 0;
                k->slices[0].p.pitchSemis = (float) semis;
                auto out = renderSlice (k, 0, sr, gp);
                const float hz = measurePitch (out, sr);
                const float cents = hz > 0 ? 1200.0f * std::log2 (hz / (150.0f * std::exp2 (semis / 12.0f))) : 9999.0f;
                const float lvl = 20.0f * std::log10 (rms (out) / refRms);
                worstCents = std::max (worstCents, std::abs (cents));
                if (mode == 0) worstLevel = std::max (worstLevel, std::abs (lvl));
                std::cout << "  " << (mode == 0 ? "formant " : "resample") << String (semis).paddedLeft (' ', 4) << " st: " << String (hz, 2)
                          << " Hz (" << String (cents, 1) << " cents), level " << String (lvl, 1) << " dB" << std::endl;
                if (semis == 7)
                    writeWav (outDir.getChildFile (String (mode == 0 ? "pitch_formant_+7.wav" : "pitch_resample_+7.wav")), out, sr);
            }
        }
        check (worstCents < 10.0f, "pitch error < 10 cents in both modes");
        check (worstLevel < 3.0f, "formant-preserving level within 3 dB");

        // stretch keeps the pitch
        auto k = std::make_shared<Kit> (*k0);
        k->slices[0].p.stretch = 2.0f;
        auto out = renderSlice (k, 0, sr, gp);
        const float hz = measurePitch (out, sr);
        const double lenRatio = (double) out.getNumSamples() / v.size();
        std::cout << "  stretch x2: length x" << String (lenRatio, 2) << ", pitch " << String (hz, 2) << " Hz" << std::endl;
        check (std::abs (lenRatio - 2.0) < 0.1 && std::abs (1200.0f * std::log2 (hz / 150.0f)) < 10.0f, "time-stretch x2 keeps pitch");

        // formant shift keeps the pitch
        auto kf = std::make_shared<Kit> (*k0);
        kf->slices[0].p.formant = 4.0f;
        const float hzF = measurePitch (renderSlice (kf, 0, sr, gp), sr);
        check (std::abs (1200.0f * std::log2 (hzF / 150.0f)) < 10.0f, "formant shift keeps pitch (" + String (hzF, 1) + " Hz)");
    }

    //--------------------------------------------------------------------------
    std::cout << "\n6. CPU load" << std::endl;
    {
        auto sp = makeSyntheticSpeech (7, sr);
        auto sd = toSample (sp.audio, sr, 2);
        auto kit = makeKit (sd);
        auto k = std::make_shared<Kit> (*kit);
        for (auto& s : k->slices) { s.p.loop = LoopMode::Forward; s.p.choke = 0; s.p.pitchSemis = 3; s.p.formant = 2; }
        SamplerEngine eng;
        eng.prepare (48000.0, 256);
        eng.setKit (k);
        GlobalParams gp;
        gp.polyphony = 16;
        gp.filterType = 1;
        gp.cutoffHz = 3000.0f;
        for (int i = 0; i < 16; ++i) eng.noteOn (60 + i % k->numPads(), 0.8f, gp);
        AudioBuffer<float> buf (2, 256);
        const int blocks = (int) (48000.0 * 10.0 / 256);
        const auto t0 = Time::getHighResolutionTicks();
        for (int b = 0; b < blocks; ++b) { buf.clear(); eng.render (buf, 0, 256, gp); }
        const double secs = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        std::cout << "  16 formant-preserving voices, 10 s audio rendered in " << String (secs * 1000.0, 1) << " ms ("
                  << String (secs / 10.0 * 100.0, 2) << "% of one core), active voices " << eng.activeVoiceCount() << std::endl;
        check (secs < 1.0, "16 voices use < 10% of a core");

        const auto ta = Time::getHighResolutionTicks();
        auto an = analyseAudio (sd->audio, sr);
        const double asecs = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - ta);
        const double dur = sd->audio.getNumSamples() / sr;
        std::cout << "  analysis: " << String (dur, 1) << " s of audio in " << String (asecs * 1000.0, 0) << " ms (" << String (dur / asecs, 0) << "x real time)" << std::endl;
        check (dur / asecs > 20.0, "analysis faster than 20x real time");
    }

    //--------------------------------------------------------------------------
    std::cout << "\n7. Randomizer" << std::endl;
    {
        auto sp = makeSyntheticSpeech (9, sr);
        auto kit = makeKit (toSample (sp.audio, sr));
        RandomSettings rs;
        rs.seed = 42;
        rs.scaleLock = true;
        rs.key = 9; rs.scale = 2;     // A minor
        const uint32_t all = 0x1ff;
        Kit a = *kit, b = *kit;
        a.slices[1].locks = lockPitch | lockPan;
        b.slices[1].locks = lockPitch | lockPan;
        Randomizer::apply (a, rs, all);
        Randomizer::apply (b, rs, all);
        bool same = a.keyMap == b.keyMap;
        for (size_t i = 0; i < a.slices.size(); ++i) same = same && a.slices[i].p == b.slices[i].p;
        check (same, "same seed gives the same result");
        check (a.slices[1].p.pitchSemis == 0.0f && a.slices[1].p.pan == 0.0f, "locked parameters stay untouched");
        Kit c = *kit;
        rs.seed = 43;
        Randomizer::apply (c, rs, all);
        bool differs = c.keyMap != a.keyMap;
        for (size_t i = 0; i < a.slices.size(); ++i) differs = differs || ! (a.slices[i].p == c.slices[i].p);
        check (differs, "another seed gives another result");
        bool inScale = true;
        for (auto& s : a.slices)
            if (s.cls != SliceClass::Silence && (s.locks & lockPitch) == 0 && s.pitchHz > 30.0f)
                inScale = inScale && maskHas (scaleMask (9, 2), (int) std::lround (hzToMidi (s.pitchHz)) + (int) s.p.pitchSemis);
        check (inScale, "scale lock keeps pitches in the key");
        // order shuffle keeps the multiset of slices (no slice lost)
        auto sorted = [] (std::vector<int> v) { std::sort (v.begin(), v.end()); return v; };
        check (sorted (a.keyMap) == sorted (kit->keyMap), "order shuffle permutes the pads");

        // no breath twice in a row in generated patterns
        GeneratorSettings gs;
        bool ok = true;
        for (int seed = 1; seed <= 50; ++seed)
        {
            Kit g = *kit;
            gs.seed = seed;
            gs.density = 0.9f;
            PatternGenerator::generate (g, rs, gs);
            int prev = -1;
            for (int i = 0; i < g.pattern.numSteps; ++i)
            {
                const int pad = g.pattern.steps[(size_t) i].pad;
                if (pad < 0) continue;
                if (prev >= 0 && Randomizer::slicePadClass (g, pad) == SliceClass::Breath && Randomizer::slicePadClass (g, prev) == SliceClass::Breath) ok = false;
                prev = pad;
            }
        }
        check (ok, "generator never plays two breaths in a row");
    }

    std::cout << "\n" << (failures == 0 ? "ALL TESTS PASSED" : String (failures) + " TEST(S) FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
