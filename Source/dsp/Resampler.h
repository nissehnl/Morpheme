#pragma once

#include <vector>
#include <cmath>
#include <algorithm>
#include <atomic>

namespace morpheme
{
    /**
        Offline band-limited resampler: windowed-sinc interpolation (Kaiser window,
        32 zero crossings) with the cutoff lowered to the target Nyquist when
        downsampling. Quality over speed; used on load and on sample-rate changes.
    */
    class SincResampler
    {
    public:
        SincResampler()
        {
            table.resize ((size_t) (kZeros * kRes + 2));
            const double beta = 9.0;
            const double i0b = besselI0 (beta);
            for (int i = 0; i < (int) table.size(); ++i)
            {
                const double z = (double) i / kRes;              // in zero crossings
                const double sinc = z < 1.0e-9 ? 1.0 : std::sin (pi * z) / (pi * z);
                const double r = z / kZeros;
                const double w = r >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - r * r)) / i0b;
                table[(size_t) i] = (float) (sinc * w);
            }
        }

        static int outputLength (int inLength, double inRate, double outRate)
        {
            return (int) std::ceil ((double) inLength * outRate / inRate);
        }

        /** Resamples one channel. 'cancel' may be polled to abort early (returns false). */
        bool process (const float* in, int inLength, double inRate, float* out, int outLength, double outRate,
                      const std::atomic<bool>* cancel = nullptr) const
        {
            const double step = inRate / outRate;              // input samples per output sample
            const double fc = std::min (1.0, outRate / inRate); // cutoff relative to input Nyquist
            const double halfWidth = kZeros / fc;              // in input samples
            const double gain = fc;

            for (int o = 0; o < outLength; ++o)
            {
                if (cancel != nullptr && (o & 0xffff) == 0 && cancel->load())
                    return false;

                const double t = o * step;
                const int k0 = std::max (0, (int) std::ceil (t - halfWidth));
                const int k1 = std::min (inLength - 1, (int) std::floor (t + halfWidth));
                double acc = 0.0;
                for (int k = k0; k <= k1; ++k)
                {
                    const double z = std::abs (t - (double) k) * fc * kRes;
                    const int zi = (int) z;
                    if (zi >= (int) table.size() - 1) continue;
                    const float f = (float) (z - zi);
                    const float w = table[(size_t) zi] + f * (table[(size_t) zi + 1] - table[(size_t) zi]);
                    acc += (double) in[k] * w;
                }
                out[o] = (float) (acc * gain);
            }
            return true;
        }

    private:
        static constexpr int kZeros = 32;
        static constexpr int kRes = 512;
        static constexpr double pi = 3.14159265358979323846;

        static double besselI0 (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 64; ++k)
            {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
                if (term < 1.0e-12 * sum) break;
            }
            return sum;
        }

        std::vector<float> table;
    };
}
