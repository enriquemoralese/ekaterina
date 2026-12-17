#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ekaterina
{
class SincInterpolator
{
public:
    static constexpr int taps = 16;
    static constexpr int phases = 512;
    static constexpr double cutoff = 0.9;
    static constexpr double kaiserBeta = 9.0;

    SincInterpolator() noexcept
    {
        const int half = taps / 2;
        for (int p = 0; p <= phases; ++p)
        {
            const double fraction = double (p) / phases;
            double sum = 0.0;
            std::array<double, taps> row {};
            for (int k = 0; k < taps; ++k)
            {
                const double x = double (k - half + 1) - fraction;
                const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (M_PI * cutoff * x) / (M_PI * cutoff * x);
                const double r = x / half;
                const double window = std::abs (r) >= 1.0 ? 0.0 : besselI0 (kaiserBeta * std::sqrt (1.0 - r * r)) / besselI0 (kaiserBeta);
                row[size_t (k)] = sinc * window;
                sum += row[size_t (k)];
            }
            for (int k = 0; k < taps; ++k)
                table[size_t (p * taps + k)] = float (row[size_t (k)] / sum);
        }
    }

    template <typename Sample>
    inline float read (const Sample* data, int64_t index, float fraction) const noexcept
    {
        const float phasePosition = std::clamp (fraction, 0.0f, 1.0f) * phases;
        const int phase = std::min (static_cast<int> (phasePosition), phases - 1);
        const float blend = phasePosition - float (phase);
        const float* a = table.data() + phase * taps;
        const float* b = a + taps;
        const Sample* source = data + index - (taps / 2 - 1);
        float accA = 0.0f;
        float accB = 0.0f;
        for (int k = 0; k < taps; ++k)
        {
            const float s = float (source[k]);
            accA += a[k] * s;
            accB += b[k] * s;
        }
        return accA + blend * (accB - accA);
    }

private:
    static double besselI0 (double x) noexcept
    {
        double sum = 1.0;
        double term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1e-12 * sum)
                break;
        }
        return sum;
    }

    std::array<float, (phases + 1) * taps> table {};
};
}
