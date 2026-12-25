#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ekaterina
{
inline constexpr int interpolationMargin = 16;

enum class SampleFormat
{
    int16,
    float32
};

struct SampleZone
{
    int rootNote = 60;
    int lowNote = 0;
    int highNote = 127;
    int lowVelocity = 1;
    int highVelocity = 127;
    double centsCorrection = 0.0;
    float gain = 1.0f;
    double sampleRate = 48000.0;
    int channels = 1;
    SampleFormat format = SampleFormat::int16;
    float scale = 1.0f / 32768.0f;
    int sideDecimation = 0;
    float sideScale = 0.0f;
    double inharmonicity = 0.0;
    double louderLagSeconds = 0.0;
    double waitSeconds = 0.0;
    int take = -1;
    int64_t loopStart = 0;
    int64_t loopEnd = 0;
    std::vector<int16_t> pcm16[2];
    std::vector<float> pcm32[2];

    int64_t length() const noexcept { return paddedLength (0) - 2 * interpolationMargin; }

    int64_t sideLength() const noexcept { return sideDecimation > 0 ? paddedLength (1) - 2 * interpolationMargin : 0; }

    int64_t paddedLength (int channel) const noexcept
    {
        const auto padded = format == SampleFormat::int16 ? pcm16[channel].size() : pcm32[channel].size();
        return static_cast<int64_t> (padded);
    }

    double velocityCentre() const noexcept { return 0.5 * (lowVelocity + highVelocity); }

    std::size_t bytes() const noexcept
    {
        std::size_t total = 0;
        for (int c = 0; c < 2; ++c)
            total += pcm16[c].size() * sizeof (int16_t) + pcm32[c].size() * sizeof (float);
        return total;
    }
};

SampleZone makeZone (const float* const* channelData, int numChannels, int64_t length, double sampleRate, SampleFormat format);

SampleZone makeMidSideZone (const float* mid, int64_t midLength, const float* side, int64_t sideLength, double sampleRate, int sideDecimation,
                            float sideRelativeGain, SampleFormat format);

struct SampleSet
{
    std::string name;
    std::vector<SampleZone> zones;
    double attack = 0.0;
    double release = 0.0;
    float gain = 1.0f;
    float spread = 0.0f;

    std::size_t bytes() const noexcept
    {
        std::size_t total = 0;
        for (const auto& z : zones)
            total += z.bytes();
        return total;
    }
};
}
