#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ekaterina
{
inline constexpr int routeCount = 12;
inline constexpr size_t eqBandCount = 8;

enum class Extra : size_t
{
    glide, voiceMode, mpe, human, filterMode, filterCutoff, filterReso,
    layerSample, layerHalo, layerGlass, layerAir, layerPad, layerShimmer, layerFm,
    studio, studioSource, spaceType, blend, blendOctave,
    macro1, macro2, macro3, macro4,
    lfo1Shape, lfo1Rate, lfo1Sync, lfo1Beats, lfo1Fade, lfo1Trigger,
    lfo2Shape, lfo2Rate, lfo2Sync, lfo2Beats, lfo2Fade, lfo2Trigger,
    env1Attack, env1Decay, env1Sustain, env1Release,
    env2Attack, env2Decay, env2Sustain, env2Release,
    routes,
    halfTime = routes + 3 * routeCount, halfTimeLength,
    eq, eqLevel, eqBands,
    layerSynth = eqBands + 4 * eqBandCount,
    spacePlace,
    count
};

inline constexpr size_t extraCount = size_t (Extra::count);
/** How many knobs belong to the EQ, counted from its switch. */
inline constexpr size_t eqKnobCount = size_t (Extra::layerSynth) - size_t (Extra::eq);
inline constexpr std::array<Extra, 8> layerKnobs { Extra::layerSample, Extra::layerHalo, Extra::layerGlass, Extra::layerAir, Extra::layerPad, Extra::layerShimmer, Extra::layerFm, Extra::layerSynth };
inline constexpr size_t layerCount = layerKnobs.size();
inline constexpr float layerOffDb = -48.0f;

enum class Source : int
{
    none, lfo1, lfo2, env1, env2, velocity, wheel, pressure, slide, note, random, macro1, macro2, macro3, macro4, lfo1ByWheel, lfo1ByPressure, vibratoByWheel, vibratoByPressure, count
};

inline constexpr std::array<const char*, size_t (Source::count)> sourceNames { "Off", "LFO 1", "LFO 2", "Env 1", "Env 2", "Velocity", "Wheel", "Pressure", "Slide",
                                                                              "Note", "Random", "Macro 1", "Macro 2", "Macro 3", "Macro 4", "LFO 1 x Wheel", "LFO 1 x Pressure",
                                                                              "Wheel Vibrato", "Pressure Vibrato" };
inline constexpr double vibratoHz = 5.0;

struct Target
{
    const char* id;
    const char* name;
};

inline constexpr size_t targetPitch = 1;
inline constexpr size_t targetLevel = 2;
inline constexpr size_t targetPan = 3;
inline constexpr size_t targetFmDepth = 4;
inline constexpr size_t firstKnobTarget = 5;

inline constexpr std::array<Target, 32> modulationTargets { {
    { "", "Off" }, { "", "Pitch" }, { "", "Level" }, { "", "Pan" }, { "", "FM Depth" },
    { "tone", "Tone" }, { "air", "Air" }, { "drive", "Drive" }, { "driveTone", "Drive Tone" }, { "lofi", "Lo-Fi" }, { "lofiGrit", "Grit" },
    { "tape", "Wobble" }, { "tapeAge", "Tape Age" }, { "chorus", "Chorus" }, { "chorusRate", "Chorus Rate" }, { "echo", "Echo" }, { "echoRepeats", "Repeats" },
    { "space", "Reverb" }, { "spaceLength", "Reverb Length" }, { "pump", "Pump" }, { "width", "Width" },
    { "filterCutoff", "Filter" }, { "filterReso", "Resonance" },
    { "layerSample", "Recording" }, { "layerHalo", "Halo" }, { "layerGlass", "Glass" }, { "layerAir", "Breath" }, { "layerPad", "Pad" }, { "layerShimmer", "Shimmer" }, { "layerFm", "FM" },
    { "studio", "Studio" }, { "layerSynth", "Synth" },
} };

inline constexpr std::array<double, 10> lfoBeats { 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0, 8.0, 16.0 };

inline float hashedValue (int64_t step, uint32_t seed) noexcept
{
    auto x = uint32_t (step) * 0x9E3779B9u ^ seed;
    x ^= x >> 16;
    x *= 0x85EBCA6Bu;
    x ^= x >> 13;
    x *= 0xC2B2AE35u;
    x ^= x >> 16;
    return float (int32_t (x)) * (1.0f / 2147483648.0f);
}

/** Value from -1 to 1 of a low-frequency shape at a position counted in cycles. */
inline float lfoValue (int shape, double cycles, uint32_t seed) noexcept
{
    const double whole = std::floor (cycles);
    const float p = float (cycles - whole);
    switch (shape)
    {
        case 1: return p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
        case 2: return p < 0.96f ? 2.0f * p / 0.96f - 1.0f : 1.0f - 2.0f * (p - 0.96f) / 0.04f;
        case 3:
        {
            const float edge = 0.03f;
            if (p < edge)
                return -1.0f + 2.0f * p / edge;
            if (p < 0.5f)
                return 1.0f;
            return p < 0.5f + edge ? 1.0f - 2.0f * (p - 0.5f) / edge : -1.0f;
        }
        case 4:
        {
            const float t = std::min (1.0f, p / 0.04f);
            return hashedValue (int64_t (whole) - 1, seed) * (1.0f - t) + hashedValue (int64_t (whole), seed) * t;
        }
        case 5:
        {
            const float t = p * p * (3.0f - 2.0f * p);
            return hashedValue (int64_t (whole), seed) * (1.0f - t) + hashedValue (int64_t (whole) + 1, seed) * t;
        }
        default: return float (std::sin (2.0 * M_PI * double (p)));
    }
}

/** An attack at the bottom of its range starts at full level. */
inline constexpr float instantAttack = 0.00101f;

class ModEnvelope
{
public:
    void start() noexcept
    {
        level = 0.0f;
        stage = Stage::attack;
    }

    void release() noexcept
    {
        if (stage != Stage::idle)
            stage = Stage::release;
    }

    float advance (double seconds, float attack, float decay, float sustain, float releaseSeconds) noexcept
    {
        switch (stage)
        {
            case Stage::attack:
                level = attack <= instantAttack ? 1.0f : level + float (seconds / double (attack));
                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::decay;
                }
                break;
            case Stage::decay: approach (sustain, seconds, decay); break;
            case Stage::release: approach (0.0f, seconds, releaseSeconds); break;
            case Stage::idle: break;
        }
        return level;
    }

private:
    enum class Stage { idle, attack, decay, release };

    void approach (float goal, double seconds, float time) noexcept
    {
        level = goal + (level - goal) * float (std::exp (-5.0 * seconds / std::max (0.001, double (time))));
    }

    float level = 0.0f;
    Stage stage = Stage::idle;
};

/** How far a full bend moves one note when every note has its own channel. */
inline constexpr double mpeBendSemitones = 48.0;
}
