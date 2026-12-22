#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace ekaterina
{
class PadWaves
{
public:
    static constexpr int size = 4096;
    static constexpr std::array<int, 18> harmonicLimits { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512 };
    static constexpr double topHz = 16000.0;

    static const PadWaves& shared();

    struct View
    {
        const float* warm;
        const float* glass;
    };

    View view (double frequencyHz, double sampleRate, bool hollow = false) const noexcept;

    static float read (const float* table, uint32_t phase) noexcept
    {
        const uint32_t index = phase >> 20;
        const float fraction = float (phase & 0xFFFFFu) * (1.0f / 1048576.0f);
        return table[index] + (table[index + 1] - table[index]) * fraction;
    }

    float sine (uint32_t phase) const noexcept { return read (sineTable.data(), phase); }

private:
    PadWaves();

    std::vector<float> sineTable;
    std::array<std::vector<float>, harmonicLimits.size()> warmTables;
    std::array<std::vector<float>, harmonicLimits.size()> glassTables;
    std::array<std::vector<float>, harmonicLimits.size()> hollowTables;
    std::array<std::vector<float>, harmonicLimits.size()> organTables;
};
}
