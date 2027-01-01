#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ekaterina
{
class StateVariableFilter
{
public:
    void setup (double cutoffHz, double sampleRate, double q = 0.7071) noexcept
    {
        const double limited = std::clamp (cutoffHz, 10.0, 0.45 * sampleRate);
        g = float (std::tan (M_PI * limited / sampleRate));
        k = float (1.0 / q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void copyCoefficients (const StateVariableFilter& other) noexcept
    {
        g = other.g;
        k = other.k;
        a1 = other.a1;
        a2 = other.a2;
        a3 = other.a3;
    }

    void reset() noexcept
    {
        ic1 = 0.0f;
        ic2 = 0.0f;
    }

    /** As if it had been hearing this level for a while, so it can enter under a note without a jump. */
    void settle (float x) noexcept
    {
        ic1 = 0.0f;
        ic2 = x;
    }

    inline float lowpass (float x) noexcept
    {
        tick (x);
        return v2;
    }

    inline float bandpass (float x) noexcept
    {
        tick (x);
        return v1;
    }

    inline float highpass (float x) noexcept
    {
        tick (x);
        return x - k * v1 - v2;
    }

private:
    inline void tick (float x) noexcept
    {
        const float v3 = x - ic2;
        v1 = a1 * ic1 + a2 * v3;
        v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
    }

    float g = 0.0f;
    float k = 1.4142f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float a3 = 0.0f;
    float ic1 = 0.0f;
    float ic2 = 0.0f;
    float v1 = 0.0f;
    float v2 = 0.0f;
};

class Biquad
{
public:
    void setShelf (bool high, double frequency, double gainDb, double sampleRate) noexcept
    {
        const double a = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * std::min (frequency, 0.45 * sampleRate) / sampleRate;
        const double cw = std::cos (w);
        const double alpha = std::sin (w) / 2.0 * std::sqrt (2.0);
        const double sa = 2.0 * std::sqrt (a) * alpha;
        double b0, b1, b2, a0, a1v, a2v;
        if (high)
        {
            b0 = a * ((a + 1) + (a - 1) * cw + sa);
            b1 = -2 * a * ((a - 1) + (a + 1) * cw);
            b2 = a * ((a + 1) + (a - 1) * cw - sa);
            a0 = (a + 1) - (a - 1) * cw + sa;
            a1v = 2 * ((a - 1) - (a + 1) * cw);
            a2v = (a + 1) - (a - 1) * cw - sa;
        }
        else
        {
            b0 = a * ((a + 1) - (a - 1) * cw + sa);
            b1 = 2 * a * ((a - 1) - (a + 1) * cw);
            b2 = a * ((a + 1) - (a - 1) * cw - sa);
            a0 = (a + 1) + (a - 1) * cw + sa;
            a1v = -2 * ((a - 1) + (a + 1) * cw);
            a2v = (a + 1) + (a - 1) * cw - sa;
        }
        set (b0 / a0, b1 / a0, b2 / a0, a1v / a0, a2v / a0);
    }

    void setPeak (double frequency, double gainDb, double q, double sampleRate) noexcept
    {
        const double a = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * std::min (frequency, 0.45 * sampleRate) / sampleRate;
        const double alpha = std::sin (w) / (2.0 * q);
        const double cw = std::cos (w);
        const double a0 = 1 + alpha / a;
        set ((1 + alpha * a) / a0, -2 * cw / a0, (1 - alpha * a) / a0, -2 * cw / a0, (1 - alpha / a) / a0);
    }

    void setHighpass (double frequency, double sampleRate) noexcept
    {
        const double w = 2.0 * M_PI * std::min (frequency, 0.45 * sampleRate) / sampleRate;
        const double alpha = std::sin (w) / std::sqrt (2.0);
        const double cw = std::cos (w);
        const double a0 = 1 + alpha;
        set ((1 + cw) / 2 / a0, -(1 + cw) / a0, (1 + cw) / 2 / a0, -2 * cw / a0, (1 - alpha) / a0);
    }

    void reset() noexcept
    {
        z1 = 0.0f;
        z2 = 0.0f;
    }

    inline float process (float x) noexcept
    {
        const float y = b0f * x + z1;
        z1 = b1f * x - a1f * y + z2;
        z2 = b2f * x - a2f * y;
        return y;
    }

private:
    void set (double b0, double b1, double b2, double a1, double a2) noexcept
    {
        b0f = float (b0);
        b1f = float (b1);
        b2f = float (b2);
        a1f = float (a1);
        a2f = float (a2);
    }

    float b0f = 1.0f;
    float b1f = 0.0f;
    float b2f = 0.0f;
    float a1f = 0.0f;
    float a2f = 0.0f;
    float z1 = 0.0f;
    float z2 = 0.0f;
};

class Noise
{
public:
    void seed (uint32_t s) noexcept { state = s == 0 ? 1u : s; }

    inline float next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float (int32_t (state)) * (1.0f / 2147483648.0f);
    }

private:
    uint32_t state = 0x9E3779B9u;
};
}
