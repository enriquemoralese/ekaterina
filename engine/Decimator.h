#pragma once

#include <array>
#include <cmath>

namespace ekaterina
{
/** Halves the sample rate with a linear-phase filter. */
class Decimator
{
public:
    static constexpr int taps = 127;
    static constexpr int latency = (taps - 1) / 4;

    Decimator() noexcept
    {
        const auto bessel = [] (double x)
        {
            double sum = 1.0;
            double term = 1.0;
            for (int k = 1; k < 30; ++k)
            {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };
        double total = 0.0;
        std::array<double, taps> shape {};
        for (int i = 0; i < taps; ++i)
        {
            const double x = i - (taps - 1) / 2;
            const double edge = 2.0 * x / (taps - 1);
            const double window = bessel (9.0 * std::sqrt (std::max (0.0, 1.0 - edge * edge))) / bessel (9.0);
            shape[size_t (i)] = window * (x == 0.0 ? 0.5 : std::sin (M_PI * 0.5 * x) / (M_PI * x));
            total += shape[size_t (i)];
        }
        for (int i = 0; i < taps; ++i)
            weights[size_t (i)] = float (shape[size_t (i)] / total);
    }

    void reset() noexcept
    {
        history.fill (0.0f);
        write = 0;
    }

    /** Reads 2n samples and writes n. Input and output may be the same buffer. */
    void process (const float* input, float* output, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            push (input[2 * i]);
            push (input[2 * i + 1]);
            float sum = 0.0f;
            const float* x = history.data() + write;
            for (int k = 0; k < taps; ++k)
                sum += weights[size_t (k)] * x[k];
            output[i] = sum;
        }
    }

private:
    void push (float x) noexcept
    {
        history[size_t (write)] = x;
        history[size_t (write + taps)] = x;
        write = (write + 1) % taps;
    }

    std::array<float, taps> weights {};
    std::array<float, 2 * taps> history {};
    int write = 0;
};
}
