#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ekaterina
{
enum class MoveKind : size_t { underwater, fullReverb, count };

inline constexpr size_t moveKinds = size_t (MoveKind::count);

/** A stretch of the song, in bars counted from 0. `to` is where it is over. */
struct MoveSection
{
    int from = 0;
    int to = 8;
    /** True when it begins with all the effect and clears, false when the effect comes in little by little. */
    bool clears = true;

    bool operator== (const MoveSection&) const = default;
};

using MoveLane = std::vector<MoveSection>;

inline constexpr size_t mostSections = 32;
inline constexpr int lastSongBar = 1024;

/** How much of the effect there is at a place of a section that goes from 0 to 1. */
inline float moveShape (double place, bool clears) noexcept
{
    const float at = float (std::clamp (clears ? 1.0 - place : place, 0.0, 1.0));
    return at * at * (3.0f - 2.0f * at);
}

/** In order, inside the song and without touching each other, whatever comes in. */
inline MoveLane tidy (MoveLane lane)
{
    std::stable_sort (lane.begin(), lane.end(), [] (const auto& a, const auto& b) { return a.from < b.from; });
    MoveLane clean;
    for (auto one : lane)
    {
        one.from = std::max (one.from, clean.empty() ? 0 : clean.back().to);
        one.to = std::min (one.to, lastSongBar);
        if (one.to > one.from && clean.size() < mostSections)
            clean.push_back (one);
    }
    return clean;
}

struct MoveDescription
{
    const char* id;
    const char* name;
    float initial;
    bool stepped;
};

enum class Move : size_t { underwaterOn, underwaterDepth, reverbOn, reverbDepth, count };

/** They belong to the song and not to the sound, so presets never touch them. */
inline constexpr std::array<MoveDescription, size_t (Move::count)> moveDescriptions { {
    { "underwater", "Underwater", 1.0f, true },
    { "underwaterDepth", "Underwater Depth", 0.8f, false },
    { "fullReverb", "Full Reverb", 1.0f, true },
    { "fullReverbDepth", "Full Reverb Depth", 0.8f, false },
} };

/** What the effects do by themselves along the song. The window writes it and the engines read it, without locks. */
class Moves
{
public:
    void set (MoveKind kind, const MoveLane& lane) noexcept
    {
        auto& slots = sections[size_t (kind)];
        for (size_t i = 0; i < slots.size(); ++i)
            slots[i].store (i < lane.size() ? pack (lane[i]) : 0u, std::memory_order_relaxed);
    }

    void setKnob (size_t move, float value) noexcept { knobs[move].store (std::isfinite (value) ? std::clamp (value, 0.0f, 1.0f) : moveDescriptions[move].initial, std::memory_order_relaxed); }

    /** How much of an effect the song asks for at a bar, from 0 to 1. */
    float amount (MoveKind kind, double bar) const noexcept
    {
        const size_t lane = size_t (kind);
        if (! (bar >= 0.0) || bar >= double (lastSongBar) || knobs[2 * lane].load (std::memory_order_relaxed) < 0.5f)
            return 0.0f;
        for (const auto& slot : sections[lane])
        {
            const uint32_t packed = slot.load (std::memory_order_relaxed);
            if (packed == 0)
                return 0.0f;
            const auto one = unpack (packed);
            if (bar >= double (one.from) && bar < double (one.to))
                return knobs[2 * lane + 1].load (std::memory_order_relaxed) * moveShape ((bar - one.from) / double (one.to - one.from), one.clears);
        }
        return 0.0f;
    }

    /** Beats in a bar of the song. */
    std::atomic<double> beatsPerBar { 4.0 };

private:
    static uint32_t pack (const MoveSection& s) noexcept { return uint32_t (s.from) | uint32_t (s.to) << 12 | uint32_t (s.clears) << 24 | 1u << 25; }
    static MoveSection unpack (uint32_t x) noexcept { return { int (x & 0xfffu), int (x >> 12 & 0xfffu), (x >> 24 & 1u) != 0 }; }

    std::array<std::array<std::atomic<uint32_t>, mostSections>, moveKinds> sections {};
    std::array<std::atomic<float>, size_t (Move::count)> knobs { moveDescriptions[0].initial, moveDescriptions[1].initial, moveDescriptions[2].initial, moveDescriptions[3].initial };
};
}
