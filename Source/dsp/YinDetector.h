#pragma once

#include <vector>
#include <cmath>
#include <algorithm>

namespace morpheme
{
    /**
        FFT-accelerated YIN pitch detector (de Cheveigné & Kawahara, 2002).

        The difference function is built from an FFT cross-correlation plus
        running energy sums, so a full analysis costs one forward/inverse
        FFT pair regardless of the lag range. All memory is allocated in
        prepare(); analyse() is real-time safe.
    */
    class YinDetector
    {
    public:
        struct Result
        {
            float periodSamples = 0.0f; // 0 = no estimate
            float aperiodicity  = 1.0f; // CMNDF minimum, 0 = perfectly periodic
            float rms           = 0.0f;
            float meanDiff      = 0.0f; // mean of the difference function over lags 1..best
            int   integerLag    = 0;
        };

        void prepare (int maxPeriodSamples)
        {
            maxLag  = std::max (8, maxPeriodSamples);
            window  = maxLag;                  // max integration window
            frame   = window + maxLag;         // max samples consumed per analysis
            cumEnergy.assign ((size_t) frame + 1, 0.0f);
            diff.assign ((size_t) maxLag + 2, 0.0f);
            cmndf.assign ((size_t) maxLag + 2, 1.0f);
            cumDiff.assign ((size_t) maxLag + 2, 0.0f);
        }

        /** x must hold (integrationWindow + lagLimit) samples, oldest first.
            integrationWindow and lagLimit must not exceed the prepared maximum. */
        Result analyse (const float* x, int integrationWindow, int minLag, int lagLimit, float threshold)
        {
            Result res;
            lagLimit = std::clamp (lagLimit, 8, maxLag);
            minLag   = std::clamp (minLag, 2, lagLimit - 2);
            window   = std::clamp (integrationWindow, 8, maxLag);
            frame    = window + lagLimit;

            // energy + RMS
            cumEnergy[0] = 0.0f;
            for (int i = 0; i < frame; ++i)
                cumEnergy[(size_t) i + 1] = cumEnergy[(size_t) i] + x[i] * x[i];
            res.rms = std::sqrt (cumEnergy[(size_t) frame] / (float) frame);
            if (res.rms < 1.0e-6f)
                return res;

            // difference function (direct form: the analysis runs on a decimated
            // signal, so W * L is small and this beats an FFT round-trip)
            diff[0]  = 0.0f;
            cmndf[0] = 1.0f;
            float running = 0.0f;
            for (int tau = 1; tau <= lagLimit; ++tau)
            {
                float d = 0.0f;
                const float* xa = x;
                const float* xb = x + tau;
                for (int j = 0; j < window; ++j)
                {
                    const float e = xa[j] - xb[j];
                    d += e * e;
                }
                diff[(size_t) tau] = d;
                running += d;
                cumDiff[(size_t) tau] = running;
                cmndf[(size_t) tau] = running > 0.0f ? d * (float) tau / running : 1.0f;
            }

            // absolute threshold: first dip below threshold, then walk to its local minimum
            int best = -1;
            for (int tau = minLag; tau < lagLimit; ++tau)
            {
                if (cmndf[(size_t) tau] < threshold)
                {
                    while (tau + 1 < lagLimit && cmndf[(size_t) tau + 1] < cmndf[(size_t) tau])
                        ++tau;
                    best = tau;
                    break;
                }
            }

            if (best < 0)
            {
                // no dip under threshold: report global minimum with its (poor) aperiodicity
                float mn = 2.0f;
                for (int tau = minLag; tau < lagLimit; ++tau)
                    if (cmndf[(size_t) tau] < mn) { mn = cmndf[(size_t) tau]; best = tau; }
                if (best < 0) return res;
            }

            // parabolic interpolation on the raw difference function
            float period = (float) best;
            if (best > 1 && best < lagLimit)
            {
                const float s0 = diff[(size_t) best - 1], s1 = diff[(size_t) best], s2 = diff[(size_t) best + 1];
                const float denom = s0 - 2.0f * s1 + s2;
                if (std::abs (denom) > 1.0e-12f)
                    period += std::clamp (0.5f * (s0 - s2) / denom, -0.5f, 0.5f);
            }

            res.periodSamples = period;
            res.aperiodicity  = cmndf[(size_t) best];
            res.meanDiff      = cumDiff[(size_t) best] / (float) best;
            res.integerLag    = best;
            return res;
        }

        /** CMNDF value at a (possibly fractional) lag from the last analysis. */
        float aperiodicityAt (float lag) const noexcept
        {
            const int i = (int) std::lround (lag);
            if (i < 1 || i >= (int) cmndf.size()) return 1.0f;
            return cmndf[(size_t) i];
        }

    private:
        int maxLag = 0, window = 0, frame = 0;
        std::vector<float> cumEnergy, diff, cmndf, cumDiff;
    };
}
