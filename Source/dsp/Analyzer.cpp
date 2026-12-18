#include "Analyzer.h"
#include "Resampler.h"
#include "YinDetector.h"
#include <juce_dsp/juce_dsp.h>
#include <numeric>

namespace morpheme
{
    namespace
    {
        constexpr double kRate = 16000.0;   // analysis rate
        constexpr int kHop = 80;            // 5 ms
        constexpr int kWin = 400;           // 25 ms
        constexpr int kFftOrder = 9;        // 512
        constexpr int kFft = 1 << kFftOrder;
        constexpr int kYinWin = 320;        // 20 ms
        constexpr int kYinMinLag = 16;      // 1000 Hz
        constexpr int kYinMaxLag = 267;     // 60 Hz
        constexpr int kChangeBands = 20;

        inline float toDb (double power) { return (float) (10.0 * std::log10 (power + 1.0e-12)); }

        float percentile (std::vector<float> v, float p)
        {
            if (v.empty()) return 0.0f;
            const size_t k = (size_t) std::clamp ((double) p * (double) (v.size() - 1), 0.0, (double) (v.size() - 1));
            std::nth_element (v.begin(), v.begin() + (ptrdiff_t) k, v.end());
            return v[k];
        }

        template <typename T>
        std::vector<T> medianFilter (const std::vector<T>& x, int radius)
        {
            std::vector<T> out (x.size());
            std::vector<T> tmp;
            for (int i = 0; i < (int) x.size(); ++i)
            {
                tmp.clear();
                for (int j = std::max (0, i - radius); j <= std::min ((int) x.size() - 1, i + radius); ++j)
                    tmp.push_back (x[(size_t) j]);
                std::nth_element (tmp.begin(), tmp.begin() + (ptrdiff_t) (tmp.size() / 2), tmp.end());
                out[(size_t) i] = tmp[tmp.size() / 2];
            }
            return out;
        }

        std::vector<float> smooth (const std::vector<float>& x, int radius)
        {
            // triangular smoothing
            std::vector<float> out (x.size());
            for (int i = 0; i < (int) x.size(); ++i)
            {
                double s = 0.0, w = 0.0;
                for (int j = -radius; j <= radius; ++j)
                {
                    const int k = i + j;
                    if (k < 0 || k >= (int) x.size()) continue;
                    const double wt = radius + 1 - std::abs (j);
                    s += wt * x[(size_t) k];
                    w += wt;
                }
                out[(size_t) i] = (float) (s / w);
            }
            return out;
        }
    }

    //==========================================================================
    std::vector<float> mixToMono (const juce::AudioBuffer<float>& audio)
    {
        const int n = audio.getNumSamples(), nc = audio.getNumChannels();
        std::vector<float> m ((size_t) n, 0.0f);
        if (nc == 0) return m;
        for (int c = 0; c < nc; ++c)
        {
            const float* x = audio.getReadPointer (c);
            for (int i = 0; i < n; ++i) m[(size_t) i] += x[i];
        }
        const float g = 1.0f / (float) nc;
        for (auto& v : m) v *= g;
        return m;
    }

    //==========================================================================
    std::shared_ptr<Analysis> analyseAudio (const juce::AudioBuffer<float>& audio, double sampleRate,
                                            AnalysisProgress* progress)
    {
        auto setProgress = [progress] (float v) { if (progress) progress->value = v; };
        auto cancelled = [progress] { return progress != nullptr && progress->cancel.load(); };

        auto result = std::make_shared<Analysis>();
        result->sourceRate = sampleRate;
        result->hopSeconds = kHop / kRate;

        // ---- mono, DC removed ---------------------------------------------------
        auto mono = mixToMono (audio);
        {
            float xm1 = 0.0f, ym1 = 0.0f;
            const float r = 1.0f - (float) (2.0 * juce::MathConstants<double>::pi * 20.0 / sampleRate);
            for (auto& v : mono) { const float y = v - xm1 + r * ym1; xm1 = v; ym1 = y; v = y; }
        }
        if (mono.empty()) return result;

        // ---- resample to the analysis rate -------------------------------------------
        std::vector<float> x16;
        if (std::abs (sampleRate - kRate) < 1.0)
            x16 = mono;
        else
        {
            x16.resize ((size_t) SincResampler::outputLength ((int) mono.size(), sampleRate, kRate));
            SincResampler rs;
            if (! rs.process (mono.data(), (int) mono.size(), sampleRate, x16.data(), (int) x16.size(), kRate,
                              progress ? &progress->cancel : nullptr))
                return nullptr;
        }
        setProgress (0.15f);

        const int n16 = (int) x16.size();
        const int numFrames = std::max (1, (n16 + kHop - 1) / kHop);
        const int pad = kYinWin + kYinMaxLag + kWin;
        std::vector<float> padded ((size_t) (n16 + 2 * pad), 0.0f);
        std::copy (x16.begin(), x16.end(), padded.begin() + pad);
        auto at = [&] (int i) -> const float* { return padded.data() + pad + i; };

        // ---- frame loop ---------------------------------------------------------------
        juce::dsp::FFT fft (kFftOrder);
        std::vector<float> window ((size_t) kWin);
        double winSq = 0.0;
        for (int i = 0; i < kWin; ++i)
        {
            window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (kWin - 1));
            winSq += (double) window[(size_t) i] * window[(size_t) i];
        }
        const double norm = 2.0 / ((double) kFft * winSq);
        const double binHz = kRate / kFft;

        std::vector<float> fftBuf ((size_t) kFft * 2);
        std::vector<float> power ((size_t) kFft / 2 + 1), prevDb ((size_t) kFft / 2 + 1, -100.0f);
        std::vector<std::array<float, kChangeBands>> bandVec ((size_t) numFrames);

        // log-spaced band edges (in bins) for the spectral-change measure, 150 Hz .. 7.5 kHz
        std::array<int, kChangeBands + 1> edges {};
        for (int b = 0; b <= kChangeBands; ++b)
            edges[(size_t) b] = (int) std::round (150.0 * std::pow (7500.0 / 150.0, (double) b / kChangeBands) / binHz);

        YinDetector yin;
        yin.prepare (kYinWin);

        auto& frames = result->frames;
        frames.resize ((size_t) numFrames);
        std::vector<float> rawPitch ((size_t) numFrames, 0.0f), rawAper ((size_t) numFrames, 1.0f);

        for (int f = 0; f < numFrames; ++f)
        {
            if ((f & 255) == 0)
            {
                if (cancelled()) return nullptr;
                setProgress (0.15f + 0.6f * (float) f / (float) numFrames);
            }

            auto& fr = frames[(size_t) f];
            const int centre = f * kHop;
            const float* w0 = at (centre - kWin / 2);

            // time domain: rms + zero crossings
            double ms = 0.0;
            int zc = 0;
            for (int i = 0; i < kWin; ++i)
            {
                ms += (double) w0[i] * w0[i];
                if (i > 0 && ((w0[i] >= 0.0f) != (w0[i - 1] >= 0.0f))) ++zc;
            }
            fr.rmsDb = toDb (ms / kWin);
            fr.zcr = (float) zc * (float) kRate / (float) kWin;

            // spectrum
            std::fill (fftBuf.begin(), fftBuf.end(), 0.0f);
            for (int i = 0; i < kWin; ++i) fftBuf[(size_t) i] = w0[i] * window[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (fftBuf.data(), true);
            for (int k = 0; k <= kFft / 2; ++k)
                power[(size_t) k] = (float) ((double) fftBuf[(size_t) k] * fftBuf[(size_t) k] * norm);

            double son = 0, high = 0, total = 0, cent = 0, hfc = 0, logSum = 0, linSum = 0, flux = 0;
            int nFlat = 0, nFlux = 0;
            for (int k = 3; k <= kFft / 2; ++k)
            {
                const double p = power[(size_t) k], hz = k * binHz;
                total += p;
                cent += p * hz;
                hfc += p * k;
                if (hz >= 400.0 && hz < 3000.0) son += p;
                if (hz >= 3500.0) high += p;
                if (k >= 10 && k <= 250)
                {
                    logSum += std::log (p + 1.0e-12);
                    linSum += p;
                    ++nFlat;
                    const float db = toDb (std::max (p, 1.0e-9));
                    flux += std::clamp (db - prevDb[(size_t) k], 0.0f, 20.0f);
                    prevDb[(size_t) k] = db;
                    ++nFlux;
                }
            }
            fr.sonDb = toDb (son);
            fr.highDb = toDb (high);
            fr.centroid = total > 1.0e-12 ? (float) (cent / total) : 0.0f;
            fr.hfc = toDb (hfc / (kFft / 2));
            fr.flatness = (nFlat > 0 && linSum > 1.0e-12) ? (float) (std::exp (logSum / nFlat) / (linSum / nFlat)) : 1.0f;
            fr.flux = nFlux > 0 ? (float) (flux / nFlux) : 0.0f;

            for (int b = 0; b < kChangeBands; ++b)
            {
                double e = 0.0;
                for (int k = edges[(size_t) b]; k < std::max (edges[(size_t) b] + 1, edges[(size_t) b + 1]); ++k)
                    e += power[(size_t) std::min (k, kFft / 2)];
                bandVec[(size_t) f][(size_t) b] = toDb (e);
            }

            // pitch
            const auto r = yin.analyse (at (centre - kYinWin / 2), kYinWin, kYinMinLag, kYinMaxLag, 0.15f);
            if (r.periodSamples > 0.0f)
            {
                rawPitch[(size_t) f] = (float) kRate / r.periodSamples;
                rawAper[(size_t) f] = r.aperiodicity;
            }
        }
        setProgress (0.78f);

        // ---- levels ------------------------------------------------------------------
        {
            std::vector<float> lv;
            lv.reserve (frames.size());
            for (auto& fr : frames) lv.push_back (fr.rmsDb);
            result->floorDb = percentile (lv, 0.10f);
            result->peakDb = percentile (lv, 0.99f);
            if (result->floorDb < result->peakDb - 50.0f)
                // real pauses exist: sit just above the noise floor (quiet breaths stay audible)
                result->silenceDb = std::max ({ result->floorDb + 12.0f, result->peakDb - 62.0f, -96.0f });
            else
                // continuous material without pauses: relative threshold
                result->silenceDb = std::max (result->peakDb - 45.0f, result->floorDb - 3.0f);
        }

        // ---- voicing (smoothed) ------------------------------------------------------------
        {
            std::vector<int> v ((size_t) numFrames);
            for (int f = 0; f < numFrames; ++f)
            {
                auto& fr = frames[(size_t) f];
                fr.silent = fr.rmsDb < result->silenceDb;
                fr.aperiodicity = rawAper[(size_t) f];
                const bool periodic = rawAper[(size_t) f] < 0.25f && rawPitch[(size_t) f] > 55.0f;
                // voiced energy sits low: reject "periodic" noise dominated by the top octaves
                const bool sonorant = fr.sonDb > fr.highDb - 6.0f;
                v[(size_t) f] = (! fr.silent && periodic && sonorant) ? 1 : 0;
            }
            v = medianFilter (v, 2);
            // clean-up: fill 1-frame holes, drop voiced blips shorter than 20 ms
            for (int f = 1; f + 1 < numFrames; ++f)
                if (! v[(size_t) f] && v[(size_t) f - 1] && v[(size_t) f + 1]) v[(size_t) f] = 1;
            for (int f = 0; f < numFrames;)
            {
                if (! v[(size_t) f]) { ++f; continue; }
                int g = f;
                while (g < numFrames && v[(size_t) g]) ++g;
                if (g - f < 4) for (int i = f; i < g; ++i) v[(size_t) i] = 0;
                f = g;
            }
            auto pitch = medianFilter (rawPitch, 2);
            for (int f = 0; f < numFrames; ++f)
            {
                frames[(size_t) f].voiced = v[(size_t) f] != 0;
                frames[(size_t) f].pitchHz = frames[(size_t) f].voiced ? pitch[(size_t) f] : 0.0f;
            }
        }

        // ---- spectral change ---------------------------------------------------------------
        for (int f = 0; f < numFrames; ++f)
        {
            const int a = std::max (0, f - 2), b = std::min (numFrames - 1, f + 2);
            double d = 0.0;
            for (int k = 0; k < kChangeBands; ++k)
            {
                const float va = std::max (bandVec[(size_t) a][(size_t) k], result->silenceDb - 20.0f);
                const float vb = std::max (bandVec[(size_t) b][(size_t) k], result->silenceDb - 20.0f);
                d += (double) (vb - va) * (vb - va);
            }
            frames[(size_t) f].change = (float) std::sqrt (d / kChangeBands);
        }
        setProgress (0.85f);

        // ---- pitch marks (source rate) -------------------------------------------------------
        {
            const double sr = sampleRate;
            const int64_t n = (int64_t) mono.size();

            // low-passed copy (2-pole, ~900 Hz) emphasises the glottal pulses
            std::vector<float> lp (mono.size());
            {
                const double w = 2.0 * juce::MathConstants<double>::pi * 900.0 / sr;
                const double a = std::exp (-w);
                double y1 = 0.0, y2 = 0.0;
                for (size_t i = 0; i < mono.size(); ++i)
                {
                    y1 = (1.0 - a) * mono[i] + a * y1;
                    y2 = (1.0 - a) * y1 + a * y2;
                    lp[i] = (float) y2;
                }
            }

            auto& marks = result->marks;
            auto& periods = result->markPeriod;
            auto& voicedFlags = result->markVoiced;
            const double hopSrc = result->hopSeconds * sr;
            const double unvoicedHop = 0.005 * sr;
            uint32_t rng = 0x9e3779b9u;
            auto jitter = [&rng] { rng = rng * 1664525u + 1013904223u; return (double) (rng >> 8) / 16777216.0; };

            auto fillUnvoiced = [&] (double from, double to)
            {
                double p = from;
                while (p < to)
                {
                    const double h = unvoicedHop * (0.8 + 0.4 * jitter());
                    marks.push_back (p);
                    periods.push_back ((float) h);
                    voicedFlags.push_back (0);
                    p += h;
                }
            };

            double cursor = 0.0;
            int f = 0;
            while (f < numFrames)
            {
                if (! frames[(size_t) f].voiced) { ++f; continue; }
                int g = f;
                while (g < numFrames && frames[(size_t) g].voiced) ++g;
                if (g - f >= 3)
                {
                    const int64_t s0 = std::max<int64_t> (0, (int64_t) ((f - 0.5) * hopSrc));
                    const int64_t s1 = std::min<int64_t> (n, (int64_t) ((g - 0.5) * hopSrc));
                    auto periodAt = [&] (double pos)
                    {
                        const int fi = std::clamp ((int) std::lround (pos / hopSrc), f, g - 1);
                        const float hz = frames[(size_t) fi].pitchHz;
                        return hz > 30.0f ? sr / hz : unvoicedHop;
                    };

                    // polarity from the stronger peak direction over the run
                    double posPk = 0.0, negPk = 0.0;
                    for (int64_t i = s0; i < s1; ++i) { posPk = std::max (posPk, (double) lp[(size_t) i]); negPk = std::max (negPk, (double) -lp[(size_t) i]); }
                    const float pol = posPk >= negPk ? 1.0f : -1.0f;
                    auto peakIn = [&] (int64_t a, int64_t b)
                    {
                        a = std::clamp<int64_t> (a, 0, n - 1);
                        b = std::clamp<int64_t> (b, a + 1, n);
                        int64_t best = a;
                        float bv = -1.0e9f;
                        for (int64_t i = a; i < b; ++i)
                            if (pol * lp[(size_t) i] > bv) { bv = pol * lp[(size_t) i]; best = i; }
                        return best;
                    };

                    double P = periodAt ((double) s0);
                    int64_t m = peakIn (s0, s0 + (int64_t) P);
                    fillUnvoiced (cursor, (double) m - P * 0.5);
                    std::vector<double> run { (double) m };
                    while (true)
                    {
                        P = periodAt ((double) m);
                        const double pred = (double) m + P;
                        if (pred + 0.3 * P >= (double) s1) break;
                        const int64_t nm = peakIn ((int64_t) (pred - 0.3 * P), (int64_t) (pred + 0.3 * P));
                        m = nm > m ? nm : (int64_t) pred;
                        run.push_back ((double) m);
                    }
                    for (size_t k = 0; k < run.size(); ++k)
                    {
                        const double prev = k > 0 ? run[k] - run[k - 1] : (run.size() > 1 ? run[1] - run[0] : periodAt (run[0]));
                        const double next = k + 1 < run.size() ? run[k + 1] - run[k] : prev;
                        marks.push_back (run[k]);
                        periods.push_back ((float) std::max (8.0, std::min (prev, next)));
                        voicedFlags.push_back (1);
                    }
                    cursor = run.back() + periods.back();
                }
                f = g;
            }
            fillUnvoiced (cursor, (double) n);
        }

        setProgress (1.0f);
        return result;
    }

    //==========================================================================
    int64_t snapToZeroCrossing (const SampleData& sample, int64_t pos)
    {
        const auto& a = sample.audio;
        const int n = a.getNumSamples();
        if (pos <= 0 || pos >= n) return std::clamp<int64_t> (pos, 0, n);
        const int radius = std::max (8, (int) (sample.sampleRate * 0.0015));
        auto value = [&] (int i)
        {
            float s = 0.0f;
            for (int c = 0; c < a.getNumChannels(); ++c) s += a.getSample (c, i);
            return s;
        };
        int best = -1, bestDist = radius + 1;
        float prev = value (std::max (0, (int) pos - radius - 1));
        for (int i = std::max (1, (int) pos - radius); i <= std::min (n - 1, (int) pos + radius); ++i)
        {
            const float v = value (i);
            if ((v >= 0.0f) != (prev >= 0.0f))
            {
                const int pick = std::abs (v) < std::abs (prev) ? i : i - 1;
                const int d = std::abs (pick - (int) pos);
                if (d < bestDist) { bestDist = d; best = pick; }
            }
            prev = v;
        }
        return best >= 0 ? best : pos;
    }

    std::vector<int64_t> innerBoundaries (const std::vector<Slice>& slices)
    {
        std::vector<int64_t> b;
        for (size_t i = 1; i < slices.size(); ++i) b.push_back (slices[i].start);
        return b;
    }

    //==========================================================================
    namespace
    {
        SliceClass classifyUnvoiced (const Analysis& an, int a, int b)
        {
            const auto& fr = an.frames;
            a = std::max (0, a); b = std::min ((int) fr.size(), b);
            int n = 0;
            double cent = 0, level = 0, flat = 0, highShare = 0;
            float maxFlux = 0;
            int first = -1;
            for (int f = a; f < b; ++f)
            {
                const auto& x = fr[(size_t) f];
                if (x.silent) continue;
                if (first < 0) first = f;
                ++n;
                cent += x.centroid;
                level += x.rmsDb;
                flat += x.flatness;
                highShare += std::pow (10.0, (x.highDb - x.rmsDb) / 10.0);
                maxFlux = std::max (maxFlux, x.flux);
            }
            if (n == 0) return SliceClass::Silence;
            cent /= n; level /= n; flat /= n; highShare /= n;
            const double dur = n * an.hopSeconds;
            bool afterSilence = first <= 0;
            for (int f = std::max (0, first - 6); f < first; ++f)
                if (fr[(size_t) f].silent) afterSilence = true;

            if (dur < 0.065 && (maxFlux > 5.0f || afterSilence))
                return SliceClass::Plosive;
            if (cent > 3200.0 || highShare > 0.45)
                return SliceClass::Fricative;
            if (level < an.peakDb - 16.0 || dur > 0.22)
                return SliceClass::Breath;
            return SliceClass::Fricative;
        }
    }

    void classifySlice (Slice& s, const Analysis& an)
    {
        const auto& fr = an.frames;
        if (fr.empty()) return;
        const int a = an.frameAt (s.start), b = std::max (a + 1, an.frameAt (s.end));
        int silent = 0, voiced = 0, firstV = -1, lastV = -1;
        double level = 0;
        std::vector<float> pitches;
        for (int f = a; f < b; ++f)
        {
            const auto& x = fr[(size_t) f];
            if (x.silent) ++silent;
            level += std::pow (10.0, x.rmsDb / 10.0);
            if (x.voiced)
            {
                ++voiced;
                if (firstV < 0) firstV = f;
                lastV = f;
                pitches.push_back (x.pitchHz);
            }
        }
        const int n = b - a;
        s.levelDb = (float) (10.0 * std::log10 (level / n + 1.0e-12));
        s.pitchHz = 0.0f;
        if (! pitches.empty())
        {
            std::nth_element (pitches.begin(), pitches.begin() + (ptrdiff_t) (pitches.size() / 2), pitches.end());
            s.pitchHz = pitches[pitches.size() / 2];
        }
        s.onset = s.coda = SliceClass::Voiced;

        if (silent >= (int) std::ceil (0.85 * n) || (silent == n))
        {
            s.cls = SliceClass::Silence;
            return;
        }
        const int nonSilent = n - silent;
        if (voiced >= std::max (3, nonSilent / 4))
        {
            s.cls = SliceClass::Voiced;
            if (firstV - a >= 3)
            {
                const auto c = classifyUnvoiced (an, a, firstV);
                if (c != SliceClass::Silence) s.onset = c == SliceClass::Breath ? SliceClass::Fricative : c;
            }
            if (b - 1 - lastV >= 4)
            {
                const auto c = classifyUnvoiced (an, lastV + 1, b);
                if (c != SliceClass::Silence) s.coda = c == SliceClass::Breath ? SliceClass::Fricative : c;
            }
            return;
        }
        s.cls = classifyUnvoiced (an, a, b);
    }

    //==========================================================================
    namespace
    {
        struct Cut { int frame; float strength; };

        /** Non-silent stretches separated by silences of at least minGap frames. */
        std::vector<std::pair<int, int>> findPhrases (const Analysis& an, int minGap)
        {
            const auto& fr = an.frames;
            const int n = (int) fr.size();
            std::vector<std::pair<int, int>> out;
            int f = 0;
            while (f < n)
            {
                while (f < n && fr[(size_t) f].silent) ++f;
                if (f >= n) break;
                int start = f, end = f;
                // extend while silences are shorter than minGap
                while (end < n)
                {
                    while (end < n && ! fr[(size_t) end].silent) ++end;
                    int g = end;
                    while (g < n && fr[(size_t) g].silent) ++g;
                    if (g >= n || g - end >= minGap) break;
                    end = g;
                }
                out.push_back ({ start, end });
                f = end;
            }
            return out;
        }

        /** Syllable nuclei + boundaries inside one phrase [pa, pb). Returns internal cuts. */
        void syllableCuts (const Analysis& an, int pa, int pb, float sensitivity, int minLenFrames,
                           std::vector<Cut>& cuts)
        {
            const auto& fr = an.frames;
            std::vector<float> e ((size_t) (pb - pa));
            for (int f = pa; f < pb; ++f)
                e[(size_t) (f - pa)] = fr[(size_t) f].sonDb;
            e = smooth (e, 3);
            // unvoiced frames are pushed down so consonants separate vowels; short unvoiced flickers
            // inside sustained (sung, reverberant) vowels are not consonants and are left alone
            std::vector<float> v (e.size());
            for (int f = pa; f < pb; ++f)
                v[(size_t) (f - pa)] = e[(size_t) (f - pa)];
            for (int f = pa; f < pb;)
            {
                if (fr[(size_t) f].voiced) { ++f; continue; }
                int g = f;
                while (g < pb && ! fr[(size_t) g].voiced) ++g;
                const bool edge = f == pa || g == pb;
                float dip = 0.0f, hiRise = 0.0f;
                if (! edge)
                {
                    const float around = std::min (e[(size_t) (f - 1 - pa)], e[(size_t) (g - pa)]);
                    const float hiAround = std::max (fr[(size_t) f - 1].highDb, fr[(size_t) g].highDb);
                    const float rLo = std::min (fr[(size_t) f - 1].rmsDb, fr[(size_t) g].rmsDb);
                    const float rHi = std::max (fr[(size_t) f - 1].rmsDb, fr[(size_t) g].rmsDb);
                    for (int i = f; i < g; ++i)
                    {
                        dip = std::max (dip, around - e[(size_t) (i - pa)]);
                        hiRise = std::max (hiRise, fr[(size_t) i].highDb - hiAround);
                        dip = std::max (dip, rLo - fr[(size_t) i].rmsDb);          // closure
                        hiRise = std::max (hiRise, fr[(size_t) i].rmsDb - rHi);    // burst
                    }
                }
                // a consonant changes the level (closure, burst, vowel band drop) or brings noise
                // above 3.5 kHz; a flicker in a held or reverberant vowel does neither
                if (edge || g - f >= 8 || dip > 3.0f || hiRise > 4.0f)
                    for (int i = f; i < g; ++i) v[(size_t) (i - pa)] -= 20.0f;
                f = g;
            }

            const int n = (int) v.size();
            const float promThr = juce::jmap (sensitivity, 8.0f, 1.0f);
            float phraseMax = -200.0f;
            for (int i = 0; i < n; ++i) if (fr[(size_t) (pa + i)].voiced) phraseMax = std::max (phraseMax, e[(size_t) i]);
            const float levelThr = std::max (an.silenceDb + 8.0f, phraseMax - juce::jmap (sensitivity, 25.0f, 40.0f));

            // local maxima
            std::vector<int> peaks;
            for (int i = 0; i < n; ++i)
            {
                if (! fr[(size_t) (pa + i)].voiced || e[(size_t) i] < levelThr) continue;
                bool isMax = true;
                for (int j = std::max (0, i - 3); j <= std::min (n - 1, i + 3) && isMax; ++j)
                    if (v[(size_t) j] > v[(size_t) i] || (v[(size_t) j] == v[(size_t) i] && j < i)) isMax = false;
                if (isMax) peaks.push_back (i);
            }

            // topographic prominence
            std::vector<std::pair<int, float>> nuclei;
            for (size_t k = 0; k < peaks.size(); ++k)
            {
                const int p = peaks[k];
                float lmin = v[(size_t) p], rmin = v[(size_t) p];
                for (int j = p - 1; j >= 0; --j) { if (v[(size_t) j] > v[(size_t) p]) break; lmin = std::min (lmin, v[(size_t) j]); }
                for (int j = p + 1; j < n; ++j) { if (v[(size_t) j] > v[(size_t) p]) break; rmin = std::min (rmin, v[(size_t) j]); }
                const float prom = v[(size_t) p] - std::max (lmin, rmin);
                // loudness context (+-1 s): quiet peaks (reverb tails, background) must stand out more
                float localMax = e[(size_t) p];
                for (int j = std::max (0, p - 200); j < std::min (n, p + 200); ++j)
                    if (fr[(size_t) (pa + j)].voiced) localMax = std::max (localMax, e[(size_t) j]);
                const float below = localMax - e[(size_t) p];
                (void) below;
                const float thr = promThr;
                if (prom >= thr) nuclei.push_back ({ p, prom });
            }

            // enforce minimum spacing (keep the more prominent)
            const int minSpacing = std::max (minLenFrames, 14); // >= 70 ms between vowel centres
            bool changed = true;
            while (changed && nuclei.size() > 1)
            {
                changed = false;
                for (size_t k = 0; k + 1 < nuclei.size(); ++k)
                {
                    if (nuclei[k + 1].first - nuclei[k].first < minSpacing)
                    {
                        nuclei.erase (nuclei.begin() + (ptrdiff_t) (nuclei[k].second < nuclei[k + 1].second ? k : k + 1));
                        changed = true;
                        break;
                    }
                }
            }

            // boundary between consecutive nuclei
            for (size_t k = 0; k + 1 < nuclei.size(); ++k)
            {
                const int a = nuclei[k].first, b = nuclei[k + 1].first;
                int m = a + 1;
                for (int i = a + 1; i < b; ++i)
                    if (v[(size_t) i] < v[(size_t) m]) m = i;
                const float top = std::min (v[(size_t) a], v[(size_t) b]);
                const float thr = v[(size_t) m] + 0.4f * (top - v[(size_t) m]);
                int c0 = m, c1 = m;
                auto low = [&] (int i) { return v[(size_t) i] < thr || ! fr[(size_t) (pa + i)].voiced; };
                while (c0 - 1 > a && low (c0 - 1)) --c0;
                while (c1 + 1 < b && low (c1 + 1)) ++c1;

                // Walk back from the next vowel over its onset consonant(s) and cut where they start
                // (maximal onset), but stop at a closure: a stop's release starts the syllable.
                auto F = [&] (int i) -> const FrameFeatures& { return fr[(size_t) (pa + i)]; };
                int cut = m;
                int j = c1;
                if (F (j).silent)
                {
                    cut = j + 1;                                   // end of a closure / short pause
                }
                else if (! F (j).voiced)
                {
                    float runMax = F (j).rmsDb;
                    while (j - 1 > a && ! F (j - 1).voiced && ! F (j - 1).silent)
                    {
                        const float r = F (j - 1).rmsDb;
                        // closure dip inside the unvoiced stretch (e.g. "ks|j"): a valley with louder
                        // unvoiced frames on both sides. Stop after it.
                        if (r < runMax - 12.0f)
                        {
                            bool valley = false;
                            for (int q = j - 2; q > a && q >= j - 9; --q)
                            {
                                if (F (q).voiced || F (q).silent) break;
                                if (F (q).rmsDb > r + 8.0f) { valley = true; break; }
                            }
                            if (valley) break;
                        }
                        runMax = std::max (runMax, r);
                        --j;
                    }
                    cut = j;
                }
                else
                {
                    // voiced consonant (nasal, liquid, voiced stop/fricative): start of the low stretch,
                    // unless that stretch is long, then its deepest point
                    while (j - 1 > a && F (j - 1).voiced && v[(size_t) j - 1] < thr) --j;
                    cut = (c1 - j) * an.hopSeconds > 0.12 ? m : j;
                    if (j - 1 > a && ! F (j - 1).voiced && ! F (j - 1).silent && (c1 - j) * an.hopSeconds < 0.06)
                    {
                        // unvoiced part before a voiced onset ("sl", "sm"): include it
                        while (j - 1 > a && ! F (j - 1).voiced && ! F (j - 1).silent) --j;
                        cut = j;
                    }
                }
                cut = std::clamp (cut, a + 1, b - 1);
                cuts.push_back ({ pa + cut, top - v[(size_t) m] });
            }

            // split off breaths at the phrase edges
            auto unvoicedRun = [&] (int from, int dir)
            {
                int i = from, len = 0;
                while (i >= pa && i < pb && ! fr[(size_t) i].voiced) { i += dir; ++len; }
                return len;
            };
            const int breathMin = (int) (0.15 / an.hopSeconds);
            const int headLen = unvoicedRun (pa, 1);
            if (headLen >= breathMin && headLen < pb - pa - 4 && ! nuclei.empty())
                if (classifyUnvoiced (an, pa, pa + headLen) == SliceClass::Breath)
                    cuts.push_back ({ pa + headLen, 6.0f });
            const int tailLen = unvoicedRun (pb - 1, -1);
            if (tailLen >= breathMin && tailLen < pb - pa - 4 && ! nuclei.empty())
                if (classifyUnvoiced (an, pb - tailLen, pb) == SliceClass::Breath)
                    cuts.push_back ({ pb - tailLen, 6.0f });
        }

        void phonemeCuts (const Analysis& an, int pa, int pb, float sensitivity, std::vector<Cut>& cuts)
        {
            const auto& fr = an.frames;
            // segment labels: 0 silent, 1 voiced, 2 unvoiced; merge runs shorter than 15 ms
            std::vector<int> lab ((size_t) (pb - pa));
            for (int f = pa; f < pb; ++f)
                lab[(size_t) (f - pa)] = fr[(size_t) f].silent ? 0 : (fr[(size_t) f].voiced ? 1 : 2);
            lab = medianFilter (lab, 1);
            for (int i = 1; i < (int) lab.size(); ++i)
                if (lab[(size_t) i] != lab[(size_t) i - 1])
                    cuts.push_back ({ pa + i, 8.0f });

            // spectral change points inside voiced stretches
            const float thr = juce::jmap (sensitivity, 11.0f, 5.0f);
            for (int f = pa + 3; f < pb - 3; ++f)
            {
                if (! fr[(size_t) f].voiced) continue;
                const float c = fr[(size_t) f].change;
                if (c < thr) continue;
                bool isMax = true;
                for (int j = f - 4; j <= f + 4 && isMax; ++j)
                    if (j != f && j >= pa && j < pb && fr[(size_t) j].change > c) isMax = false;
                if (isMax) cuts.push_back ({ f, c - thr });
            }
        }
    }

    std::vector<Slice> segment (const Analysis& an, const SampleData& sample, const SliceSettings& st, double tempoBpm)
    {
        const int64_t length = sample.audio.getNumSamples();
        std::vector<Slice> out;
        if (length <= 0) return out;

        const auto& fr = an.frames;
        const int nf = (int) fr.size();
        const int minLenFrames = std::max (2, (int) std::round (st.minLengthMs * 0.001 / an.hopSeconds));
        const float sens = juce::jlimit (0.0f, 1.0f, st.sensitivity);

        std::vector<int64_t> bounds;   // source frames
        auto addFrameCut = [&] (int f, int prerollFrames = 0)
        {
            bounds.push_back (an.frameToSource (f - prerollFrames) - (int64_t) (0.0 * an.sourceRate));
        };

        // silences long enough to become their own slices
        auto silenceCuts = [&] (int gapFrames, const std::vector<std::pair<int, int>>& phrases)
        {
            for (auto [a, b] : phrases)
            {
                // keep 10 ms of tail and pre-roll 5 ms
                const int64_t s = std::max<int64_t> (0, an.frameToSource (a) - (int64_t) (0.008 * an.sourceRate));
                const int64_t e = std::min<int64_t> (length, an.frameToSource (b) + (int64_t) (0.012 * an.sourceRate));
                bounds.push_back (s);
                bounds.push_back (e);
            }
            juce::ignoreUnused (gapFrames);
        };

        switch (st.mode)
        {
            case SliceMode::Syllables:
            case SliceMode::Phonemes:
            {
                const int gap = (int) std::round (0.12 / an.hopSeconds);
                const auto phrases = findPhrases (an, gap);
                silenceCuts (gap, phrases);
                std::vector<Cut> cuts;
                for (auto [a, b] : phrases)
                {
                    syllableCuts (an, a, b, sens, minLenFrames, cuts);
                    if (st.mode == SliceMode::Phonemes)
                        phonemeCuts (an, a, b, sens, cuts);
                }
                for (auto& c : cuts) addFrameCut (c.frame, 1);
                break;
            }
            case SliceMode::Words:
            {
                const int gap = std::max (4, (int) std::round (juce::jmap (sens, 0.30f, 0.05f) / an.hopSeconds));
                const auto phrases = findPhrases (an, gap);
                silenceCuts (gap, phrases);
                break;
            }
            case SliceMode::Transients:
            {
                std::vector<float> od ((size_t) nf);
                for (int f = 0; f < nf; ++f)
                {
                    const float rise = f >= 2 ? std::max (0.0f, fr[(size_t) f].rmsDb - fr[(size_t) f - 2].rmsDb) : 0.0f;
                    od[(size_t) f] = fr[(size_t) f].flux + 0.5f * rise;
                }
                const float delta = juce::jmap (sens, 7.0f, 1.2f);
                int last = -100000;
                for (int f = 1; f < nf - 1; ++f)
                {
                    if (fr[(size_t) f].silent && fr[(size_t) std::min (nf - 1, f + 2)].silent) continue;
                    std::vector<float> win;
                    for (int j = std::max (0, f - 12); j <= std::min (nf - 1, f + 12); ++j) win.push_back (od[(size_t) j]);
                    std::nth_element (win.begin(), win.begin() + (ptrdiff_t) (win.size() / 2), win.end());
                    const float med = win[win.size() / 2];
                    bool isMax = true;
                    for (int j = std::max (0, f - 2); j <= std::min (nf - 1, f + 2) && isMax; ++j)
                        if (od[(size_t) j] > od[(size_t) f]) isMax = false;
                    if (isMax && od[(size_t) f] > med + delta && f - last >= minLenFrames)
                    {
                        addFrameCut (f, 1);
                        last = f;
                    }
                }
                break;
            }
            case SliceMode::Grid:
            {
                const double bpm = tempoBpm > 20.0 ? tempoBpm : 120.0;
                const double step = gridInBeats (st.gridDivision) * 60.0 / bpm * an.sourceRate;
                int firstSound = 0;
                while (firstSound < nf && fr[(size_t) firstSound].silent) ++firstSound;
                int64_t offset = firstSound < nf ? an.frameToSource (std::max (0, firstSound - 1)) : 0;
                if (offset > 0) bounds.push_back (offset);
                for (double p = (double) offset + step; p < (double) length; p += step)
                    bounds.push_back ((int64_t) p);
                break;
            }
            case SliceMode::Manual:
                break;
        }

        // sort, snap, dedupe, enforce minimum length
        for (auto& b : bounds) b = std::clamp<int64_t> (b, 0, length);
        std::sort (bounds.begin(), bounds.end());
        const bool snap = st.mode != SliceMode::Grid;
        const int64_t minLen = std::max<int64_t> (64, (int64_t) (st.minLengthMs * 0.001 * an.sourceRate));
        std::vector<int64_t> clean { 0 };
        for (auto b : bounds)
        {
            if (snap) b = snapToZeroCrossing (sample, b);
            if (b - clean.back() >= minLen && length - b >= minLen / 2)
                clean.push_back (b);
        }
        clean.push_back (length);

        for (size_t i = 0; i + 1 < clean.size(); ++i)
        {
            Slice s;
            s.start = clean[i];
            s.end = clean[i + 1];
            if (! fr.empty()) classifySlice (s, an);
            out.push_back (s);
        }

        // merge short non-silent fragments into a neighbour of a compatible class
        // (keeps e.g. a lone release burst from becoming its own pad)
        return out;
    }
}
