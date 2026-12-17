#include "Reverb.h"

#include <algorithm>
#include <cmath>

namespace ekaterina
{
namespace
{
constexpr std::array<float, Reverb::lines> baseLengthsMs { 23.3f, 27.1f, 31.7f, 36.1f, 39.7f, 44.3f, 49.1f, 53.9f,
                                                           58.7f, 64.1f, 69.7f, 75.1f, 81.7f, 89.3f, 97.1f, 106.3f };
constexpr std::array<float, Reverb::diffusers> diffuserMsLeft { 2.9f, 4.7f, 7.3f, 11.3f, 16.1f, 22.7f };
constexpr std::array<float, Reverb::diffusers> diffuserMsRight { 3.3f, 5.3f, 8.1f, 12.1f, 17.3f, 24.1f };
constexpr std::array<float, Reverb::lines> lfoHz { 0.071f, 0.113f, 0.157f, 0.199f, 0.241f, 0.283f, 0.331f, 0.373f,
                                                   0.089f, 0.131f, 0.173f, 0.217f, 0.263f, 0.307f, 0.349f, 0.397f };
constexpr float maxModulationMs = 2.0f;
constexpr float maxSizeScale = 2.0f;
constexpr float maxPredelayMs = 200.0f;
constexpr float idleThreshold = 1.0e-6f;
constexpr float outputScale = 0.6f;

int nextPowerOfTwo (int n)
{
    int p = 1;
    while (p < n)
        p <<= 1;
    return p;
}
}

void Reverb::DelayLine::allocate (int minimumLength)
{
    const int size = nextPowerOfTwo (std::max (minimumLength, 4));
    buffer.assign (size_t (size), 0.0f);
    mask = size - 1;
    write = 0;
}

void Reverb::DelayLine::clear() noexcept
{
    std::fill (buffer.begin(), buffer.end(), 0.0f);
    write = 0;
}

float Reverb::DelayLine::tapFractional (float delay) const noexcept
{
    const int whole = int (delay);
    const float t = delay - float (whole);
    const float y0 = tap (whole - 1);
    const float y1 = tap (whole);
    const float y2 = tap (whole + 1);
    const float y3 = tap (whole + 2);
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void Reverb::prepare (double sampleRate)
{
    fs = sampleRate;
    const auto ms = [this] (float m) { return int (std::ceil (m * 0.001 * fs)); };
    predelayLeft.allocate (ms (maxPredelayMs) + 2);
    predelayRight.allocate (ms (maxPredelayMs) + 2);
    for (int i = 0; i < diffusers; ++i)
    {
        diffuseLeft[size_t (i)].line.allocate (ms (diffuserMsLeft[size_t (i)]) + 2);
        diffuseLeft[size_t (i)].delay = ms (diffuserMsLeft[size_t (i)]);
        diffuseRight[size_t (i)].line.allocate (ms (diffuserMsRight[size_t (i)]) + 2);
        diffuseRight[size_t (i)].delay = ms (diffuserMsRight[size_t (i)]);
    }
    for (int i = 0; i < lines; ++i)
    {
        delays[size_t (i)].allocate (ms (baseLengthsMs[size_t (i)] * maxSizeScale + maxModulationMs) + 8);
        lfoPhase[size_t (i)] = float (i) * 2.39996f;
        lfoStep[size_t (i)] = float (2.0 * M_PI * lfoHz[size_t (i)] / fs);
    }
    configured = false;
    reset();
}

void Reverb::configure (const Patch::ReverbSettings& s) noexcept
{
    if (configured && s.decay == current.decay && s.predelayMs == current.predelayMs && s.dampingHz == current.dampingHz
        && s.size == current.size && s.modulation == current.modulation && s.lowCutHz == current.lowCutHz && s.mix == current.mix)
        return;
    current = s;
    configured = true;
    predelaySamples = std::max (1, int (std::lround (std::min (s.predelayMs, maxPredelayMs) * 0.001 * fs)));
    const float size = std::clamp (s.size, 0.3f, maxSizeScale);
    for (int i = 0; i < lines; ++i)
    {
        lengths[size_t (i)] = float (baseLengthsMs[size_t (i)] * size * 0.001 * fs);
        feedback[size_t (i)] = float (std::pow (10.0, -3.0 * double (lengths[size_t (i)]) / (std::max (0.2f, s.decay) * fs)));
    }
    dampCoefficient = float (std::exp (-2.0 * M_PI * std::min (double (s.dampingHz), 0.45 * fs) / fs));
    modulationSamples = float (s.modulation * maxModulationMs * 0.001 * fs);
    lowCutLeft.setHighpass (s.lowCutHz, fs);
    lowCutRight.setHighpass (s.lowCutHz, fs);
}

void Reverb::reset() noexcept
{
    predelayLeft.clear();
    predelayRight.clear();
    for (auto& d : diffuseLeft)
        d.line.clear();
    for (auto& d : diffuseRight)
        d.line.clear();
    for (auto& d : delays)
        d.clear();
    dampState.fill (0.0f);
    lowCutLeft.reset();
    lowCutRight.reset();
    idle = true;
    silentSamples = 0;
}

void Reverb::process (float* left, float* right, int numSamples) noexcept
{
    if (current.mix <= 0.0f)
    {
        if (! idle)
            reset();
        return;
    }

    float inputPeak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        inputPeak = std::max ({ inputPeak, std::abs (left[i]), std::abs (right[i]) });
    if (idle && inputPeak < idleThreshold)
        return;
    idle = false;

    float outputPeak = 0.0f;
    const float wet = current.mix;
    for (int i = 0; i < numSamples; ++i)
    {
        predelayLeft.push (lowCutLeft.process (left[i]));
        predelayRight.push (lowCutRight.process (right[i]));
        float inL = predelayLeft.tap (predelaySamples);
        float inR = predelayRight.tap (predelaySamples);
        for (int d = 0; d < diffusers; ++d)
        {
            inL = diffuseLeft[size_t (d)].process (inL);
            inR = diffuseRight[size_t (d)].process (inR);
        }

        std::array<float, lines> out {};
        float sum = 0.0f;
        for (int l = 0; l < lines; ++l)
        {
            auto& phase = lfoPhase[size_t (l)];
            phase += lfoStep[size_t (l)];
            if (phase > float (2.0 * M_PI))
                phase -= float (2.0 * M_PI);
            const float delay = lengths[size_t (l)] + modulationSamples * (1.0f + std::sin (phase));
            float y = delays[size_t (l)].tapFractional (delay);
            auto& state = dampState[size_t (l)];
            state = y + dampCoefficient * (state - y);
            y = state * feedback[size_t (l)];
            out[size_t (l)] = y;
            sum += y;
        }
        const float householder = sum * (2.0f / float (lines));
        for (int l = 0; l < lines; ++l)
        {
            const float input = (l & 1) == 0 ? inL : inR;
            const float sign = (l & 2) == 0 ? 1.0f : -1.0f;
            delays[size_t (l)].push (out[size_t (l)] - householder + 0.25f * sign * input);
        }

        float wetL = 0.0f;
        float wetR = 0.0f;
        for (int l = 0; l < lines; l += 2)
        {
            const float sign = (l & 4) == 0 ? 1.0f : -1.0f;
            wetL += sign * out[size_t (l)];
            wetR += sign * out[size_t (l + 1)];
        }
        wetL *= outputScale;
        wetR *= outputScale;
        left[i] += wet * wetL;
        right[i] += wet * wetR;
        outputPeak = std::max ({ outputPeak, std::abs (wetL), std::abs (wetR) });
    }

    silentSamples = (inputPeak < idleThreshold && outputPeak < idleThreshold) ? silentSamples + numSamples : 0;
    if (silentSamples > int (0.1 * fs))
        reset();
}
}
