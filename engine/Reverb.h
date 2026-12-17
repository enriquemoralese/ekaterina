#pragma once

#include "Filters.h"
#include "Patch.h"

#include <array>
#include <vector>

namespace ekaterina
{
class Reverb
{
public:
    static constexpr int lines = 16;
    static constexpr int diffusers = 6;

    void prepare (double sampleRate);
    void configure (const Patch::ReverbSettings& settings) noexcept;
    void reset() noexcept;
    void process (float* left, float* right, int numSamples) noexcept;
    bool isIdle() const noexcept { return idle; }

private:
    struct DelayLine
    {
        std::vector<float> buffer;
        int write = 0;
        int mask = 0;

        void allocate (int minimumLength);
        void clear() noexcept;
        inline void push (float x) noexcept
        {
            buffer[size_t (write)] = x;
            write = (write + 1) & mask;
        }
        inline float tap (int delay) const noexcept { return buffer[size_t ((write - delay) & mask)]; }
        float tapFractional (float delay) const noexcept;
    };

    struct Allpass
    {
        DelayLine line;
        int delay = 1;
        float gain = 0.6f;

        inline float process (float x) noexcept
        {
            const float delayed = line.tap (delay);
            const float v = x + gain * delayed;
            line.push (v);
            return delayed - gain * v;
        }
    };

    double fs = 48000.0;
    Patch::ReverbSettings current;
    bool configured = false;
    bool idle = true;
    int silentSamples = 0;

    DelayLine predelayLeft;
    DelayLine predelayRight;
    int predelaySamples = 0;
    std::array<Allpass, diffusers> diffuseLeft;
    std::array<Allpass, diffusers> diffuseRight;
    std::array<DelayLine, lines> delays;
    std::array<float, lines> lengths {};
    std::array<float, lines> feedback {};
    std::array<float, lines> dampState {};
    std::array<float, lines> lfoPhase {};
    std::array<float, lines> lfoStep {};
    float dampCoefficient = 0.5f;
    float modulationSamples = 0.0f;
    Biquad lowCutLeft;
    Biquad lowCutRight;
};
}
