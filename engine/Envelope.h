#pragma once

#include <algorithm>
#include <cmath>

namespace ekaterina
{
class Envelope
{
public:
    enum class Stage { idle, attack, sustain, release, cut };

    void prepare (double rate) noexcept { sampleRate = rate; }

    void start (double attackSeconds, double sustainDecaySeconds = 0.0) noexcept
    {
        attackStep = 1.0f / float (std::max (1.0, attackSeconds * sampleRate));
        sustainCoefficient = sustainDecaySeconds > 0.0 ? float (std::exp (std::log (endThreshold) / (sustainDecaySeconds * sampleRate))) : 1.0f;
        level = 0.0f;
        stage = Stage::attack;
    }

    void release (double releaseSeconds) noexcept
    {
        if (stage == Stage::idle || stage == Stage::cut)
            return;
        const double samples = std::max (1.0, releaseSeconds * sampleRate);
        releaseCoefficient = float (std::exp (std::log (endThreshold) / samples));
        stage = Stage::release;
    }

    void cut (double seconds) noexcept
    {
        if (stage == Stage::idle)
            return;
        cutStep = std::max (level, 1e-6f) / float (std::max (1.0, seconds * sampleRate));
        stage = Stage::cut;
    }

    inline float next() noexcept
    {
        switch (stage)
        {
            case Stage::attack:
                level += attackStep;
                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::sustain;
                }
                break;
            case Stage::sustain:
                level *= sustainCoefficient;
                if (level < endThreshold)
                    finish();
                break;
            case Stage::release:
                level *= releaseCoefficient;
                if (level < endThreshold)
                    finish();
                break;
            case Stage::cut:
                level -= cutStep;
                if (level <= 0.0f)
                    finish();
                break;
            case Stage::idle:
                break;
        }
        return level;
    }

    bool isActive() const noexcept { return stage != Stage::idle; }
    bool isReleasing() const noexcept { return stage == Stage::release || stage == Stage::cut; }
    float value() const noexcept { return level; }

private:
    void finish() noexcept
    {
        level = 0.0f;
        stage = Stage::idle;
    }

    static constexpr float endThreshold = 1.0e-4f;
    double sampleRate = 48000.0;
    float level = 0.0f;
    float attackStep = 1.0f;
    float cutStep = 1.0f;
    float releaseCoefficient = 0.999f;
    float sustainCoefficient = 1.0f;
    Stage stage = Stage::idle;
};
}
