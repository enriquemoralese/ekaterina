#include "Wavetable.h"

#include <algorithm>
#include <cmath>

namespace ekaterina
{
namespace
{
double warmAmplitude (int k) noexcept { return 1.0 / std::pow (double (k), 1.1); }

double glassAmplitude (int k) noexcept
{
    constexpr std::array<double, 16> shape { 1.0, 0.42, 0.10, 0.30, 0.05, 0.12, 0.02, 0.18, 0.02, 0.04, 0.0, 0.08, 0.0, 0.02, 0.0, 0.06 };
    return k <= int (shape.size()) ? shape[size_t (k - 1)] : 0.0;
}

double hollowAmplitude (int k) noexcept { return k % 2 == 1 ? 1.0 / std::pow (double (k), 1.25) : 0.12 / double (k); }

double organAmplitude (int k) noexcept
{
    constexpr std::array<double, 16> shape { 1.0, 0.8, 0.55, 0.32, 0.0, 0.22, 0.0, 0.2, 0.0, 0.05, 0.0, 0.06, 0.0, 0.0, 0.0, 0.05 };
    return k <= int (shape.size()) ? shape[size_t (k - 1)] : 0.0;
}

template <typename Amplitude>
std::vector<float> build (const std::vector<double>& sine, int harmonics, Amplitude amplitude)
{
    std::vector<double> sum (size_t (PadWaves::size), 0.0);
    double energy = 0.0;
    for (int k = 1; k <= PadWaves::harmonicLimits.back(); ++k)
    {
        const double a = amplitude (k);
        energy += a * a;
        if (k > harmonics || a == 0.0)
            continue;
        for (int i = 0; i < PadWaves::size; ++i)
            sum[size_t (i)] += a * sine[size_t ((int64_t (k) * i) % PadWaves::size)];
    }
    const double norm = 1.0 / std::sqrt (energy);
    std::vector<float> table (size_t (PadWaves::size + 1));
    for (int i = 0; i < PadWaves::size; ++i)
        table[size_t (i)] = float (sum[size_t (i)] * norm);
    table[size_t (PadWaves::size)] = table[0];
    return table;
}
}

PadWaves::PadWaves()
{
    std::vector<double> sine (static_cast<size_t> (size));
    for (int i = 0; i < size; ++i)
        sine[size_t (i)] = std::sin (2.0 * M_PI * i / size);
    sineTable = build (sine, 1, [] (int k) { return k == 1 ? 1.0 : 0.0; });
    for (size_t level = 0; level < harmonicLimits.size(); ++level)
    {
        warmTables[level] = build (sine, harmonicLimits[level], warmAmplitude);
        glassTables[level] = build (sine, harmonicLimits[level], glassAmplitude);
        hollowTables[level] = build (sine, harmonicLimits[level], hollowAmplitude);
        organTables[level] = build (sine, harmonicLimits[level], organAmplitude);
    }
}

const PadWaves& PadWaves::shared()
{
    static const PadWaves waves;
    return waves;
}

PadWaves::View PadWaves::view (double frequencyHz, double sampleRate, bool hollow) const noexcept
{
    const double top = std::min (topHz, 0.45 * sampleRate);
    size_t level = 0;
    while (level + 1 < harmonicLimits.size() && harmonicLimits[level + 1] * frequencyHz <= top)
        ++level;
    if (hollow)
        return { hollowTables[level].data(), organTables[level].data() };
    return { warmTables[level].data(), glassTables[level].data() };
}
}
