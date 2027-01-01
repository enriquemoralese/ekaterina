#pragma once

#include "DrawnWave.h"
#include "Color.h"
#include "Convolver.h"
#include "Drift.h"
#include "Effects.h"
#include "HalfTime.h"
#include "Envelope.h"
#include "Equalizer.h"
#include "Filters.h"
#include "Fm.h"
#include "Interpolator.h"
#include "Limiter.h"
#include "Modulation.h"
#include "Moves.h"
#include "Partials.h"
#include "Patch.h"
#include "Reverb.h"
#include "Samples.h"
#include "Synth.h"
#include "Wavetable.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace ekaterina
{
struct MidiEvent
{
    int sample = 0;
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
};

struct ParameterRange
{
    float minimum;
    float maximum;
    float defaultValue;
};

struct Parameters
{
    static constexpr ParameterRange volumeRange { -48.0f, 6.0f, -6.0f };
    static constexpr ParameterRange toneRange { 300.0f, 20000.0f, 20000.0f };
    static constexpr ParameterRange attackRange { 0.5f, 500.0f, 1.0f };
    static constexpr ParameterRange releaseRange { 0.05f, 8.0f, 0.8f };
    static constexpr ParameterRange dynamicsRange { 0.0f, 1.0f, 0.6f };
    static constexpr ParameterRange bendRangeRange { 0.0f, 24.0f, 2.0f };

    static constexpr ParameterRange unitRange { 0.0f, 1.0f, 0.0f };
    static constexpr ParameterRange spaceLengthRange { 0.2f, 20.0f, 3.5f };
    static constexpr float followPreset = -1.0f;

    std::atomic<float> volume { volumeRange.defaultValue };
    std::atomic<float> tone { toneRange.defaultValue };
    std::atomic<float> attack { attackRange.defaultValue };
    std::atomic<float> release { releaseRange.defaultValue };
    std::atomic<float> dynamics { dynamicsRange.defaultValue };
    std::atomic<float> bendRange { bendRangeRange.defaultValue };
    std::atomic<float> drive { 0.0f };
    std::atomic<float> driveTone { 0.5f };
    std::atomic<float> lofi { 0.0f };
    std::atomic<float> lofiGrit { 0.3f };
    std::atomic<float> tape { 0.0f };
    std::atomic<float> tapeAge { 0.3f };
    std::atomic<float> chorus { 0.0f };
    std::atomic<float> chorusRate { 0.4f };
    std::atomic<float> echo { 0.0f };
    std::atomic<float> echoTime { 4.0f };
    std::atomic<float> echoRepeats { 0.4f };
    std::atomic<float> space { followPreset };
    std::atomic<float> spaceLength { followPreset };
    std::atomic<float> pump { 0.0f };
    std::atomic<float> pumpRate { 1.0f };
    std::atomic<float> air { 0.0f };
    std::atomic<float> width { 1.0f };
    std::array<std::atomic<float>, extraCount> extra;

    Parameters() noexcept;
    float get (Extra e, int offset = 0) const noexcept { return extra[size_t (e) + size_t (offset)].load (std::memory_order_relaxed); }
};

struct ParameterDescription
{
    const char* id;
    const char* name;
    ParameterRange range;
    const char* unit;
    bool logarithmic;
    bool stepped = false;
};

inline constexpr size_t namedCount = 23;

inline constexpr std::array<ParameterDescription, namedCount + extraCount> parameterDescriptions { {
    { "volume", "Volume", Parameters::volumeRange, "dB", false },
    { "tone", "Tone", Parameters::toneRange, "Hz", true },
    { "attack", "Attack", Parameters::attackRange, "ms", true },
    { "release", "Release", Parameters::releaseRange, "s", true },
    { "dynamics", "Dynamics", Parameters::dynamicsRange, "", false },
    { "bendRange", "Bend Range", Parameters::bendRangeRange, "st", false, true },
    { "drive", "Drive", Parameters::unitRange, "", false },
    { "driveTone", "Drive Tone", { 0.0f, 1.0f, 0.5f }, "", false },
    { "lofi", "Lo-Fi", Parameters::unitRange, "", false },
    { "lofiGrit", "Lo-Fi Grit", { 0.0f, 1.0f, 0.3f }, "", false },
    { "tape", "Tape Wobble", Parameters::unitRange, "", false },
    { "tapeAge", "Tape Age", { 0.0f, 1.0f, 0.3f }, "", false },
    { "chorus", "Chorus", Parameters::unitRange, "", false },
    { "chorusRate", "Chorus Rate", { 0.0f, 1.0f, 0.4f }, "", false },
    { "echo", "Echo", Parameters::unitRange, "", false },
    { "echoTime", "Echo Time", { 0.0f, 7.0f, 4.0f }, "", false, true },
    { "echoRepeats", "Echo Repeats", { 0.0f, 1.0f, 0.4f }, "", false },
    { "space", "Reverb", { 0.0f, 1.0f, 0.3f }, "", false },
    { "spaceLength", "Reverb Length", Parameters::spaceLengthRange, "s", true },
    { "pump", "Pump", Parameters::unitRange, "", false },
    { "pumpRate", "Pump Rate", { 0.0f, 3.0f, 1.0f }, "", false, true },
    { "air", "Air", { -12.0f, 12.0f, 0.0f }, "dB", false },
    { "width", "Width", { 0.0f, 1.6f, 1.0f }, "", false },
    { "glide", "Glide", { 0.0f, 1.5f, 0.0f }, "s", false },
    { "voiceMode", "Mono", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "mpe", "MPE", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "human", "Human", { 0.0f, 1.0f, 0.0f }, "", false },
    { "filterMode", "Filter Type", { 0.0f, 3.0f, 0.0f }, "", false, true },
    { "filterCutoff", "Filter", { 40.0f, 18000.0f, 18000.0f }, "Hz", true },
    { "filterReso", "Resonance", { 0.0f, 1.0f, 0.0f }, "", false },
    { "layerSample", "Recording Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "layerHalo", "Halo Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "layerGlass", "Glass Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "layerAir", "Breath Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "layerPad", "Pad Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "layerShimmer", "Shimmer Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "layerFm", "FM Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "studio", "Studio", { 0.0f, 1.0f, 0.0f }, "", false },
    { "studioSource", "Studio Instrument", { 0.0f, 7.0f, 0.0f }, "", false, true },
    { "spaceType", "Reverb Type", { 0.0f, 7.0f, 0.0f }, "", false, true },
    { "blend", "Blend", { 0.0f, 1.0f, 0.7f }, "", false },
    { "blendOctave", "Blend Octave", { -2.0f, 2.0f, 0.0f }, "oct", false, true },
    { "macro1", "Macro 1", { 0.0f, 1.0f, 0.0f }, "", false },
    { "macro2", "Macro 2", { 0.0f, 1.0f, 0.0f }, "", false },
    { "macro3", "Macro 3", { 0.0f, 1.0f, 0.0f }, "", false },
    { "macro4", "Macro 4", { 0.0f, 1.0f, 0.0f }, "", false },
    { "lfo1Shape", "LFO 1 Shape", { 0.0f, 5.0f, 0.0f }, "", false, true },
    { "lfo1Rate", "LFO 1 Rate", { 0.02f, 20.0f, 1.0f }, "Hz", true },
    { "lfo1Sync", "LFO 1 Sync", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "lfo1Beats", "LFO 1 Beats", { 0.0f, 9.0f, 4.0f }, "", false, true },
    { "lfo1Fade", "LFO 1 Fade", { 0.0f, 5.0f, 0.0f }, "s", false },
    { "lfo1Trigger", "LFO 1 Restart", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "lfo2Shape", "LFO 2 Shape", { 0.0f, 5.0f, 5.0f }, "", false, true },
    { "lfo2Rate", "LFO 2 Rate", { 0.02f, 20.0f, 0.5f }, "Hz", true },
    { "lfo2Sync", "LFO 2 Sync", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "lfo2Beats", "LFO 2 Beats", { 0.0f, 9.0f, 4.0f }, "", false, true },
    { "lfo2Fade", "LFO 2 Fade", { 0.0f, 5.0f, 0.0f }, "s", false },
    { "lfo2Trigger", "LFO 2 Restart", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "env1Attack", "Env 1 Attack", { 0.001f, 10.0f, 0.01f }, "s", true },
    { "env1Decay", "Env 1 Decay", { 0.01f, 20.0f, 0.6f }, "s", true },
    { "env1Sustain", "Env 1 Sustain", { 0.0f, 1.0f, 0.0f }, "", false },
    { "env1Release", "Env 1 Release", { 0.01f, 20.0f, 0.4f }, "s", true },
    { "env2Attack", "Env 2 Attack", { 0.001f, 10.0f, 1.5f }, "s", true },
    { "env2Decay", "Env 2 Decay", { 0.01f, 20.0f, 1.0f }, "s", true },
    { "env2Sustain", "Env 2 Sustain", { 0.0f, 1.0f, 1.0f }, "", false },
    { "env2Release", "Env 2 Release", { 0.01f, 20.0f, 2.0f }, "s", true },
    { "mod1Source", "Mod 1 Source", { 0.0f, 31.0f, 17.0f }, "", false, true },
    { "mod1Target", "Mod 1 Target", { 0.0f, 63.0f, 1.0f }, "", false, true },
    { "mod1Amount", "Mod 1 Amount", { -1.0f, 1.0f, 0.02f }, "", false },
    { "mod2Source", "Mod 2 Source", { 0.0f, 31.0f, 6.0f }, "", false, true },
    { "mod2Target", "Mod 2 Target", { 0.0f, 63.0f, 6.0f }, "", false, true },
    { "mod2Amount", "Mod 2 Amount", { -1.0f, 1.0f, 0.25f }, "", false },
    { "mod3Source", "Mod 3 Source", { 0.0f, 31.0f, 18.0f }, "", false, true },
    { "mod3Target", "Mod 3 Target", { 0.0f, 63.0f, 1.0f }, "", false, true },
    { "mod3Amount", "Mod 3 Amount", { -1.0f, 1.0f, 0.02f }, "", false },
    { "mod4Source", "Mod 4 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod4Target", "Mod 4 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod4Amount", "Mod 4 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod5Source", "Mod 5 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod5Target", "Mod 5 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod5Amount", "Mod 5 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod6Source", "Mod 6 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod6Target", "Mod 6 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod6Amount", "Mod 6 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod7Source", "Mod 7 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod7Target", "Mod 7 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod7Amount", "Mod 7 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod8Source", "Mod 8 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod8Target", "Mod 8 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod8Amount", "Mod 8 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod9Source", "Mod 9 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod9Target", "Mod 9 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod9Amount", "Mod 9 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod10Source", "Mod 10 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod10Target", "Mod 10 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod10Amount", "Mod 10 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod11Source", "Mod 11 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod11Target", "Mod 11 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod11Amount", "Mod 11 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "mod12Source", "Mod 12 Source", { 0.0f, 31.0f, 0.0f }, "", false, true },
    { "mod12Target", "Mod 12 Target", { 0.0f, 63.0f, 0.0f }, "", false, true },
    { "mod12Amount", "Mod 12 Amount", { -1.0f, 1.0f, 0.0f }, "", false },
    { "halfTime", "Half-Time", { 0.0f, 1.0f, 0.0f }, "", false },
    { "halfTimeLength", "Half-Time Length", { 0.0f, 3.0f, 2.0f }, "", false, true },
    { "eq", "EQ", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "eqLevel", "EQ Output", { -12.0f, 12.0f, 0.0f }, "dB", false },
    { "eq1On", "EQ Low Cut", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "eq1Freq", "EQ Low Cut Frequency", { 20.0f, 20000.0f, 30.0f }, "Hz", true },
    { "eq1Slope", "EQ Low Cut Slope", { 0.0f, 3.0f, 1.0f }, "", false, true },
    { "eq1Q", "EQ Low Cut Resonance", { 0.5f, 4.0f, 0.7071f }, "", true },
    { "eq2On", "EQ Low Shelf", { 0.0f, 1.0f, 1.0f }, "", false, true },
    { "eq2Freq", "EQ Low Shelf Frequency", { 20.0f, 20000.0f, 120.0f }, "Hz", true },
    { "eq2Gain", "EQ Low Shelf Gain", { -30.0f, 30.0f, 0.0f }, "dB", false },
    { "eq2Q", "EQ Low Shelf Resonance", { 0.4f, 2.0f, 0.7071f }, "", true },
    { "eq3On", "EQ Bell 1", { 0.0f, 1.0f, 1.0f }, "", false, true },
    { "eq3Freq", "EQ Bell 1 Frequency", { 20.0f, 20000.0f, 300.0f }, "Hz", true },
    { "eq3Gain", "EQ Bell 1 Gain", { -30.0f, 30.0f, 0.0f }, "dB", false },
    { "eq3Q", "EQ Bell 1 Width", { 0.3f, 40.0f, 1.0f }, "", true },
    { "eq4On", "EQ Bell 2", { 0.0f, 1.0f, 1.0f }, "", false, true },
    { "eq4Freq", "EQ Bell 2 Frequency", { 20.0f, 20000.0f, 800.0f }, "Hz", true },
    { "eq4Gain", "EQ Bell 2 Gain", { -30.0f, 30.0f, 0.0f }, "dB", false },
    { "eq4Q", "EQ Bell 2 Width", { 0.3f, 40.0f, 1.0f }, "", true },
    { "eq5On", "EQ Bell 3", { 0.0f, 1.0f, 1.0f }, "", false, true },
    { "eq5Freq", "EQ Bell 3 Frequency", { 20.0f, 20000.0f, 2500.0f }, "Hz", true },
    { "eq5Gain", "EQ Bell 3 Gain", { -30.0f, 30.0f, 0.0f }, "dB", false },
    { "eq5Q", "EQ Bell 3 Width", { 0.3f, 40.0f, 1.0f }, "", true },
    { "eq6On", "EQ Bell 4", { 0.0f, 1.0f, 1.0f }, "", false, true },
    { "eq6Freq", "EQ Bell 4 Frequency", { 20.0f, 20000.0f, 6000.0f }, "Hz", true },
    { "eq6Gain", "EQ Bell 4 Gain", { -30.0f, 30.0f, 0.0f }, "dB", false },
    { "eq6Q", "EQ Bell 4 Width", { 0.3f, 40.0f, 1.0f }, "", true },
    { "eq7On", "EQ High Shelf", { 0.0f, 1.0f, 1.0f }, "", false, true },
    { "eq7Freq", "EQ High Shelf Frequency", { 20.0f, 20000.0f, 10000.0f }, "Hz", true },
    { "eq7Gain", "EQ High Shelf Gain", { -30.0f, 30.0f, 0.0f }, "dB", false },
    { "eq7Q", "EQ High Shelf Resonance", { 0.4f, 2.0f, 0.7071f }, "", true },
    { "eq8On", "EQ High Cut", { 0.0f, 1.0f, 0.0f }, "", false, true },
    { "eq8Freq", "EQ High Cut Frequency", { 20.0f, 20000.0f, 16000.0f }, "Hz", true },
    { "eq8Slope", "EQ High Cut Slope", { 0.0f, 3.0f, 1.0f }, "", false, true },
    { "eq8Q", "EQ High Cut Resonance", { 0.5f, 4.0f, 0.7071f }, "", true },
    { "layerSynth", "Synth Level", { -48.0f, 12.0f, 0.0f }, "dB", false },
    { "spacePlace", "Reverb Place", { 0.0f, 64.0f, 0.0f }, "", false, true },
} };

inline std::array<std::atomic<float>*, parameterDescriptions.size()> parameterList (Parameters& p) noexcept
{
    std::array<std::atomic<float>*, parameterDescriptions.size()> list {
        &p.volume, &p.tone, &p.attack, &p.release, &p.dynamics, &p.bendRange, &p.drive, &p.driveTone, &p.lofi, &p.lofiGrit, &p.tape, &p.tapeAge,
        &p.chorus, &p.chorusRate, &p.echo, &p.echoTime, &p.echoRepeats, &p.space, &p.spaceLength, &p.pump, &p.pumpRate, &p.air, &p.width };
    for (size_t i = 0; i < extraCount; ++i)
        list[namedCount + i] = &p.extra[i];
    return list;
}

inline Parameters::Parameters() noexcept
{
    for (size_t i = 0; i < extraCount; ++i)
        extra[i].store (parameterDescriptions[namedCount + i].range.defaultValue);
}

constexpr size_t indexOf (std::string_view id) noexcept
{
    for (size_t i = 0; i < parameterDescriptions.size(); ++i)
        if (id == parameterDescriptions[i].id)
            return i;
    return parameterDescriptions.size();
}

constexpr size_t indexOf (Extra e) noexcept { return namedCount + size_t (e); }

/** A knob value moved by a modulation offset, measured along the knob's own scale. */
inline float moved (const ParameterDescription& d, float value, float offset) noexcept
{
    if (offset == 0.0f)
        return value;
    const float next = d.logarithmic ? value * std::pow (d.range.maximum / d.range.minimum, offset) : value + offset * (d.range.maximum - d.range.minimum);
    return std::clamp (next, d.range.minimum, d.range.maximum);
}

inline std::atomic<float>* parameterById (Parameters& p, std::string_view id) noexcept
{
    for (size_t i = 0; i < parameterDescriptions.size(); ++i)
        if (id == parameterDescriptions[i].id)
            return parameterList (p)[i];
    return nullptr;
}

struct Program
{
    std::string name;
    Patch patch;
    const SampleSet* samples = nullptr;
    float baseAttack = 0.0f;
    float baseRelease = 0.0f;
    const SampleSet* studio = nullptr;
    float studioGain = 1.0f;
};

class Engine
{
public:
    static constexpr int slots = 96;
    static constexpr int polyphony = 48;
    static constexpr int maxCandidates = 64;
    static constexpr int internalBlock = 32;
    static constexpr int strikePartials = 56;
    static constexpr int haloPartials = 16;
    static constexpr int padOscillators = 6;
    static constexpr int shimmerPartials = 12;

    Engine();

    void prepare (double sampleRate);
    void publishProgram (const Program* program) noexcept { pending.store (program, std::memory_order_release); }
    const Program* programInUse() const noexcept { return inUse.load (std::memory_order_acquire); }
    void process (float* left, float* right, int numSamples, const MidiEvent* events, int numEvents) noexcept;
    void silenceAll() noexcept;
    void adoptControllers (const Engine& other) noexcept;
    int activeVoices() const noexcept;
    bool isIdle() const noexcept { return idle; }
    /** Audio that joins this engine's effects in the next process call only. Its level does not depend on the preset. */
    void setInsert (const float* left, const float* right) noexcept
    {
        insertLeft = left;
        insertRight = right;
    }
    void setTransport (double bpm, double beat, bool rolling) noexcept;
    float pumpGain() const noexcept { return effects.pumpGain(); }
    void setSpace (const SpaceKernel* kernel)
    {
        if (kernel != nullptr)
            convolver.allocate();
        pendingSpace.store (kernel, std::memory_order_release);
    }
    bool holdsSpaceMemory() const noexcept { return convolver.isAllocated(); }
    const SpaceKernel* spaceInUse() const noexcept { return spaceHeld.load (std::memory_order_acquire); }
    float shownOffset (size_t parameter) const noexcept { return shown[parameter].load (std::memory_order_relaxed); }
    float shownSource (size_t source) const noexcept { return shownSources[source].load (std::memory_order_relaxed); }
    /** Where the shown LFO is, in cycles, and what its random shapes start from. */
    double shownCycles (int lfo) const noexcept { return lfoShown[size_t (lfo)].load (std::memory_order_relaxed); }
    uint32_t shownSeed (int lfo) const noexcept { return seedShown[size_t (lfo)].load (std::memory_order_relaxed); }
    /** What the effects do along the song. Without it they only follow their knobs. */
    void setMoves (const Moves* m) noexcept { moves = m; }
    /** With the song stopped, a key sounds as it is, also when another player has the note. */
    void keyPlayed() noexcept
    {
        if (! rollingNow)
            moveBar = -1.0;
    }
    void setEffectsBypassed (bool bypassed) noexcept { effectsBypassed = bypassed; }

    Parameters parameters;
    std::array<DrawnWave, 2> waves;

private:
    struct Reader
    {
        const SampleZone* zone = nullptr;
        double position = 0.0;
        double increment = 1.0;
        float weight = 0.0f;
    };

    struct PadOscillator
    {
        uint32_t phase = 0;
        uint32_t increment = 0;
        double ratio = 1.0;
        float left = 0.0f;
        float right = 0.0f;
        Drift pitch;
    };

    struct ShimmerPartial
    {
        double ratio = 0.0;
        uint32_t phase = 0;
        uint32_t increment = 0;
        float amplitude = 0.0f;
        float left = 0.0f;
        float right = 0.0f;
        float level = 0.0f;
        Drift swell;
    };

    struct Voice
    {
        std::array<Reader, 2> readers;
        Envelope envelope;
        Envelope haloEnvelope;
        Envelope airEnvelope;
        Envelope padEnvelope;
        Envelope shimmerEnvelope;
        Envelope fmEnvelope;
        FmStack fm;
        SynthVoice synth;
        StateVariableFilter clickFilter;
        float clickLevel = 0.0f;
        float clickDecay = 0.0f;
        std::array<StateVariableFilter, 6> formant;
        Drift vowelDrift;
        PartialBank<strikePartials> strike;
        PartialBank<haloPartials> halo;
        StateVariableFilter feltLeft;
        StateVariableFilter feltRight;
        StateVariableFilter hammerFilter;
        std::array<StateVariableFilter, 4> airFilters;
        std::array<PadOscillator, padOscillators> padOscillator;
        std::array<StateVariableFilter, 4> padFilter;
        std::array<ShimmerPartial, shimmerPartials> shimmer;
        Drift padCutoff;
        Drift padShape;
        Drift bodyDrift;
        PadWaves::View padWaves {};
        uint32_t subPhase = 0;
        uint32_t subIncrement = 0;
        float padGain = 0.0f;
        float padMorph = 0.0f;
        float shimmerGain = 0.0f;
        int driftCountdown = 0;
        double driftRatio = 1.0;
        Noise noise;
        float hammerLevel = 0.0f;
        float hammerDecay = 0.0f;
        float airGain = 0.0f;
        float haloGain = 0.0f;
        float feltMix = 0.0f;
        float panLeft = 0.70710678f;
        float panRight = 0.70710678f;
        double fundamentalHz = 440.0;
        int note = -1;
        int velocity = 0;
        float velocityGain = 1.0f;
        uint64_t order = 0;
        bool keyReleased = false;
        bool heldByPedal = false;
        float lastLeft = 0.0f;
        float lastRight = 0.0f;

        int channel = 0;
        std::array<Reader, 2> studioReaders;
        Envelope studioEnvelope;
        std::array<double, 2> lfoCycles {};
        double age = 0.0;
        std::array<ModEnvelope, 2> modEnvelope;
        std::array<float, 2> modLevel {};
        float randomValue = 0.0f;
        float pressure = 0.0f;
        std::array<float, modulationTargets.size()> offset {};
        double glideFrom = 0.0;
        double glideSeconds = 0.0;
        double glideStart = 0.0;
        bool glideLands = false;
        double humanSemitones = 0.0;
        double pitchOffset = 0.0;
        std::array<float, layerCount> layerDb {};
        std::array<float, layerCount> layerGoal {};
        std::array<float, layerCount> layerGain {};
        float outLeft = 1.0f;
        float outRight = 1.0f;
        float outLeftGoal = 1.0f;
        float outRightGoal = 1.0f;
        float studioMix = 0.0f;
        float studioGoal = 0.0f;
        std::array<StateVariableFilter, 4> voiceFilter;
        int filterMode = 0;
        double cutoffHz = 18000.0;

        bool isActive() const noexcept
        {
            return synth.isActive() || studioEnvelope.isActive() || envelope.isActive() || haloEnvelope.isActive() || airEnvelope.isActive() || padEnvelope.isActive() || shimmerEnvelope.isActive()
                   || fmEnvelope.isActive();
        }
        bool isReleasing() const noexcept
        {
            if (padEnvelope.isActive())
                return padEnvelope.isReleasing();
            if (envelope.isActive())
                return envelope.isReleasing();
            if (studioEnvelope.isActive())
                return studioEnvelope.isReleasing();
            return ! isActive() || (keyReleased && ! heldByPedal);
        }
    };

    float wantedGain() const noexcept;
    void handleEvent (const MidiEvent& e) noexcept;
    void noteOn (int note, int velocity, int channel) noexcept;
    void startVoice (int note, int velocity, int channel, bool overlapping) noexcept;
    void noteOff (int note, int channel) noexcept;
    bool slideTo (int note, int velocity, int channel, bool overlapping) noexcept;
    void forgetHeld (int note, int channel) noexcept;
    void sustainPedal (bool down) noexcept;
    void releaseVoice (Voice& v) noexcept;
    void cutVoice (Voice& v, double seconds) noexcept;
    void updatePitch (Voice& v) noexcept;
    void updateBend() noexcept;
    bool usesChannels() const noexcept { return parameters.get (Extra::mpe) > 0.5f; }
    void cutAllVoices() noexcept;
    void designVoice (Voice& v) noexcept;
    void designBell (Voice& v, double stretch) noexcept;
    void designPad (Voice& v) noexcept;
    void designShimmer (Voice& v) noexcept;
    void resetEnvelopes (Voice& v) noexcept;
    void moveVoice (Voice& v, int numSamples) noexcept;
    void readRoutes() noexcept;
    float sourceValue (Source source, const Voice& v) const noexcept;
    void modulateVoice (Voice& v, int numSamples, bool snap) noexcept;
    void modulateMaster (int numSamples) noexcept;
    float live (size_t parameter, float value) const noexcept { return moved (parameterDescriptions[parameter], value, globalOffset[parameter]); }
    void adoptSpace (int numSamples) noexcept;
    void configureMaster (const Patch& patch) noexcept;
    void followSpace (int numSamples, bool immediately) noexcept;
    void followMoves (int numSamples, bool immediately) noexcept;
    void settleMoves (int numSamples) noexcept;
    float washed (float mix) const noexcept;
    float waterWanted() const noexcept;
    void sink (float* left, float* right, int numSamples) noexcept;
    EffectSettings effectSettings() const noexcept;
    double attackScale() const noexcept;
    double releaseScale() const noexcept;
    Voice* findSlot() noexcept;
    void render (float* left, float* right, int start, int numSamples) noexcept;
    void renderVoice (Voice& v, float* left, float* right, int numSamples) noexcept;

    SincInterpolator interpolator;
    const PadWaves& padWaves;
    std::array<Voice, slots> voices {};
    Voice restVoice;
    std::atomic<const Program*> pending { nullptr };
    std::atomic<const Program*> inUse { nullptr };
    const Program* current = nullptr;
    bool switchingProgram = false;

    Reverb reverb;
    EffectsRack effects;
    HalfTime halfTime;
    Equalizer equalizer;
    const Moves* moves = nullptr;
    /** How much of each move there is now. Zero leaves the sound as it was, bit by bit. */
    std::array<float, moveKinds> inMove {};
    double moveBar = -1.0;
    float waterMix = 0.0f;
    float dryDrop = 0.0f;
    std::array<std::array<StateVariableFilter, 2>, 2> water;
    Patch::ReverbSettings liveSpace;
    Degrade degrade;
    Amp amp;
    bool degradeOn = false;
    bool ampOn = false;
    std::array<Biquad, 2> highpass;
    std::array<Biquad, 2> lowShelf;
    std::array<Biquad, 2> highShelf;
    std::array<Biquad, 2> presence;
    Biquad sideHighpass;
    std::array<StateVariableFilter, 2> toneFilter;
    bool effectsBypassed = false;
    bool idle = true;

    double fs = 48000.0;
    double bendSemitones = 0.0;
    int bendValue = 8192;
    float appliedBendRange = -1.0f;
    bool bendPending = false;
    int samplesUntilBend = 0;
    float residueLeft = 0.0f;
    float residueRight = 0.0f;
    float residueCoefficient = 0.995f;
    bool pedalDown = false;
    uint64_t orderCounter = 0;
    uint32_t noiseSeed = 0x12345u;
    Limiter limiter;

    struct Route
    {
        Source source = Source::none;
        size_t target = 0;
        float amount = 0.0f;
    };
    struct HeldNote
    {
        int note = 0;
        int velocity = 0;
        int channel = 0;
    };

    const float* insertLeft = nullptr;
    const float* insertRight = nullptr;
    Convolver convolver;
    std::atomic<const SpaceKernel*> pendingSpace { nullptr };
    std::atomic<const SpaceKernel*> spaceHeld { nullptr };
    const SpaceKernel* space = nullptr;
    float spaceFade = 0.0f;

    std::array<Route, routeCount> routes {};
    int activeRoutes = 0;
    std::array<double, 2> lfoCycles {};
    std::array<float, parameterDescriptions.size()> globalOffset {};
    std::array<std::atomic<float>, parameterDescriptions.size()> shown {};
    double vibratoCycles = 0.0;
    std::array<float, size_t (Source::count)> lastSources {};
    std::array<std::atomic<float>, size_t (Source::count)> shownSources {};
    std::array<std::atomic<double>, 2> lfoShown {};
    std::array<std::atomic<uint32_t>, 2> seedShown {};
    double tempo = 140.0;
    double songBeat = 0.0;
    bool rollingNow = false;
    float wheel = 0.0f;
    std::array<float, 16> channelPressure {};
    std::array<float, 16> channelSlide {};
    std::array<int, 16> channelBend {};
    std::array<HeldNote, 16> held {};
    int heldCount = 0;
    double lastPitch = -1.0;
    std::array<uint8_t, 128> takes {};
    Noise humanNoise;
    float smoothedGain = 0.0f;
    float smoothedCutoff = 20000.0f;
    float toneMix = 0.0f;
    float toneMixStep = 1.0f / 256.0f;
    float smoothingCoefficient = 0.999f;
};
}
