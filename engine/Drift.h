#pragma once

#include "Filters.h"

#include <algorithm>

namespace ekaterina
{
class Drift
{
public:
    void start (uint32_t seed, double periodSeconds, double sampleRate) noexcept
    {
        noise.seed (seed);
        for (int i = 0; i < 4; ++i)
            noise.next();
        meanStep = float (1.0 / std::max (1.0, periodSeconds * sampleRate));
        from = noise.next();
        chooseTarget();
        position = 0.5f * (1.0f + noise.next());
    }

    float advance (int numSamples) noexcept
    {
        position += step * float (numSamples);
        if (position >= 1.0f)
        {
            from = to;
            chooseTarget();
            position = 0.0f;
        }
        const float s = position * position * (3.0f - 2.0f * position);
        return from + (to - from) * s;
    }

private:
    void chooseTarget() noexcept
    {
        to = noise.next();
        step = meanStep / (1.0f + 0.6f * noise.next());
    }

    Noise noise;
    float from = 0.0f;
    float to = 0.0f;
    float position = 0.0f;
    float step = 0.0f;
    float meanStep = 0.0f;
};
}
