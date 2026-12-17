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
    std::vector<int16_t> pcm16[2];
    std::vector<float> pcm32[2];

    int64_t length() const noexcept
    {
        const auto padded = format == SampleFormat::int16 ? pcm16[0].size() : pcm32[0].size();
        return static_cast<int64_t> (padded) - 2 * interpolationMargin;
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

struct SampleSet
{
    std::string name;
    std::vector<SampleZone> zones;

    std::size_t bytes() const noexcept
    {
        std::size_t total = 0;
        for (const auto& z : zones)
            total += z.bytes();
        return total;
    }
};
}
