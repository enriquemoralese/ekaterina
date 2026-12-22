#pragma once

#include <algorithm>
#include <cmath>

namespace ekaterina
{
class Limiter
{
public:
    static constexpr float ceiling = 0.89f;

    void prepare (double sampleRate) noexcept
    {
        release = float (std::exp (-1.0 / (0.4 * sampleRate)));
        holdSamples = int (0.05 * sampleRate);
        level = 0.0f;
        hold = 0;
    }

    inline void process (float& left, float& right) noexcept
    {
        const float now = std::max (std::abs (left), std::abs (right));
        if (now >= level)
        {
            level = now;
            hold = holdSamples;
        }
        else if (hold > 0)
            --hold;
        else
            level *= release;
        if (level > ceiling)
        {
            const float reduction = ceiling / level;
            left *= reduction;
            right *= reduction;
        }
    }

private:
    float level = 0.0f;
    float release = 0.999f;
    int hold = 0;
    int holdSamples = 0;
};
}
