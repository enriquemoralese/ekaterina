#pragma once

#include <algorithm>
#include <cmath>

namespace ekaterina::tuning
{
inline constexpr int stretchStartNote = 72;
inline constexpr int stretchEndNote = 96;
inline constexpr double maxStretchCents = 8.0;

constexpr double curveCents (double note)
{
    if (note <= stretchStartNote)
        return 0.0;
    const double t = (note - stretchStartNote) / double (stretchEndNote - stretchStartNote);
    return maxStretchCents * std::min (t, 1.0);
}

inline double frequencyHz (double note, double extraSemitones = 0.0)
{
    return 440.0 * std::exp2 ((note - 69.0 + curveCents (note) / 100.0 + extraSemitones) / 12.0);
}
}
