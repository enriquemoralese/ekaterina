#pragma once

#include "Patch.h"
#include "Wavetable.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ekaterina
{
class FmStack
{
public:
    static constexpr int pairs = 3;

    void clear() noexcept
    {
        gain = 0.0f;
        depthScale = 1.0f;
        for (auto& p : pair)
            p.amplitude = 0.0f;
    }

    void start (const Patch& patch, float velocity, double fundamentalHz, double sampleRate) noexcept
    {
        const auto& f = patch.fm;
        gain = f.gainDb <= silentDb ? 0.0f : 0.35f * std::pow (10.0f, f.gainDb / 20.0f);
        const std::array<const Patch::FmPair*, pairs> source { &patch.fm1, &patch.fm2, &patch.fm3 };
        const double pitch = fundamentalHz / 261.6256;
        const double ring = std::pow (pitch, -0.35);
        const double bright = std::clamp (std::pow (pitch, -0.3), 0.35, 1.6) * (1.0 - f.touch + f.touch * (0.25 + 1.1 * velocity));
        for (size_t i = 0; i < pair.size(); ++i)
        {
            const auto& s = *source[i];
            auto& p = pair[i];
            p = {};
            p.ratio = s.ratio;
            p.modRatio = s.modRatio;
            p.amplitude = s.level;
            p.amplitudeStep = s.decay > 0.0f ? coefficient (s.decay * ring, sampleRate) : 1.0f;
            p.index = float (s.index * bright);
            p.floor = p.index * s.indexSustain;
            p.indexStep = coefficient (s.indexDecay * ring, sampleRate);
            const float side = i % 2 == 0 ? f.width : -f.width;
            for (size_t v = 0; v < 2; ++v)
            {
                const float angle = float (M_PI_4) * (1.0f + (v == 0 ? -side : side));
                p.left[v] = std::cos (angle);
                p.right[v] = std::sin (angle);
            }
        }
        tremoloDepth = f.tremolo;
        tremoloStep = uint32_t (f.tremoloHz / sampleRate * 4294967296.0);
        tremoloPhase = 0;
        detune = f.detuneCents;
        retune (fundamentalHz, sampleRate);
    }

    void retune (double fundamentalHz, double sampleRate) noexcept
    {
        const double top = 0.45 * sampleRate;
        for (auto& p : pair)
        {
            const double carrier = p.ratio * fundamentalHz;
            const double modulator = p.modRatio * fundamentalHz;
            const double half = std::min (std::exp2 (0.5 * detune / 1200.0), 1.0 + 0.6 / std::max (20.0, carrier));
            p.audible = carrier < top;
            p.maxIndex = float (std::max (0.0, (top - carrier) / std::max (1.0, modulator) - 1.0));
            for (size_t v = 0; v < 2; ++v)
            {
                const double shift = v == 0 ? 1.0 / half : half;
                p.carrierStep[v] = step (carrier * shift, sampleRate);
                p.modulatorStep[v] = step (modulator * shift, sampleRate);
            }
        }
    }

    void setDepth (float scale) noexcept { depthScale = scale; }

    bool isOn() const noexcept { return gain > 0.0f; }

    bool isRinging() const noexcept
    {
        for (const auto& p : pair)
            if (p.audible && p.amplitude > 1.0e-5f)
                return true;
        return false;
    }

    inline void render (const PadWaves& waves, float& left, float& right) noexcept
    {
        float l = 0.0f;
        float r = 0.0f;
        for (auto& p : pair)
        {
            if (! p.audible || p.amplitude <= 1.0e-5f)
                continue;
            const float depth = std::min (p.index * depthScale, p.maxIndex) * float (4294967296.0 / (2.0 * M_PI));
            for (size_t v = 0; v < 2; ++v)
            {
                const auto bend = uint32_t (int64_t (depth * waves.sine (p.modulator[v])));
                const float s = waves.sine (p.carrier[v] + bend) * p.amplitude;
                p.carrier[v] += p.carrierStep[v];
                p.modulator[v] += p.modulatorStep[v];
                l += s * p.left[v];
                r += s * p.right[v];
            }
            p.index = p.floor + (p.index - p.floor) * p.indexStep;
            p.amplitude *= p.amplitudeStep;
        }
        if (tremoloDepth > 0.0f)
        {
            const float t = tremoloDepth * waves.sine (tremoloPhase);
            tremoloPhase += tremoloStep;
            l *= 1.0f + t;
            r *= 1.0f - t;
        }
        left += gain * l;
        right += gain * r;
    }

private:
    struct Pair
    {
        double ratio = 1.0;
        double modRatio = 1.0;
        std::array<uint32_t, 2> carrier { 0, 0 };
        std::array<uint32_t, 2> modulator { 0, 0 };
        std::array<uint32_t, 2> carrierStep {};
        std::array<uint32_t, 2> modulatorStep {};
        std::array<float, 2> left {};
        std::array<float, 2> right {};
        float amplitude = 0.0f;
        float amplitudeStep = 1.0f;
        float index = 0.0f;
        float floor = 0.0f;
        float indexStep = 1.0f;
        float maxIndex = 0.0f;
        bool audible = false;
    };

    static float coefficient (double t60, double sampleRate) noexcept
    {
        return float (std::exp (std::log (1.0e-3) / (std::max (t60, 1.0e-3) * sampleRate)));
    }

    static uint32_t step (double hz, double sampleRate) noexcept
    {
        return uint32_t (std::min (hz / sampleRate, 0.49) * 4294967296.0);
    }

    std::array<Pair, pairs> pair {};
    float gain = 0.0f;
    float depthScale = 1.0f;
    double detune = 0.0;
    float tremoloDepth = 0.0f;
    uint32_t tremoloPhase = 0;
    uint32_t tremoloStep = 0;
};
}
