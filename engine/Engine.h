#pragma once

#include "Color.h"
#include "Drift.h"
#include "Effects.h"
#include "Envelope.h"
#include "Filters.h"
#include "Fm.h"
#include "Interpolator.h"
#include "Partials.h"
#include "Patch.h"
#include "Reverb.h"
#include "Samples.h"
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

inline constexpr std::array<ParameterDescription, 23> parameterDescriptions { {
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
    { "space", "Space", { 0.0f, 1.0f, 0.3f }, "", false },
    { "spaceLength", "Space Length", Parameters::spaceLengthRange, "s", true },
    { "pump", "Pump", Parameters::unitRange, "", false },
    { "pumpRate", "Pump Rate", { 0.0f, 3.0f, 1.0f }, "", false, true },
    { "air", "Air", { -12.0f, 12.0f, 0.0f }, "dB", false },
    { "width", "Width", { 0.0f, 1.6f, 1.0f }, "", false },
} };

inline std::array<std::atomic<float>*, parameterDescriptions.size()> parameterList (Parameters& p) noexcept
{
    return { &p.volume, &p.tone, &p.attack, &p.release, &p.dynamics, &p.bendRange, &p.drive, &p.driveTone, &p.lofi, &p.lofiGrit, &p.tape, &p.tapeAge,
             &p.chorus, &p.chorusRate, &p.echo, &p.echoTime, &p.echoRepeats, &p.space, &p.spaceLength, &p.pump, &p.pumpRate, &p.air, &p.width };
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
    int activeVoices() const noexcept;
    bool isIdle() const noexcept { return idle; }
    void setTransport (double bpm, double beat, bool rolling) noexcept { effects.setTransport (bpm, beat, rolling); }
    float pumpGain() const noexcept { return effects.pumpGain(); }
    void setEffectsBypassed (bool bypassed) noexcept { effectsBypassed = bypassed; }

    Parameters parameters;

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

        bool isActive() const noexcept
        {
            return envelope.isActive() || haloEnvelope.isActive() || airEnvelope.isActive() || padEnvelope.isActive() || shimmerEnvelope.isActive()
                   || fmEnvelope.isActive();
        }
        bool isReleasing() const noexcept
        {
            if (padEnvelope.isActive())
                return padEnvelope.isReleasing();
            if (envelope.isActive())
                return envelope.isReleasing();
            return ! isActive() || (keyReleased && ! heldByPedal);
        }
    };

    void handleEvent (const MidiEvent& e) noexcept;
    void noteOn (int note, int velocity) noexcept;
    void noteOff (int note) noexcept;
    void sustainPedal (bool down) noexcept;
    void releaseVoice (Voice& v) noexcept;
    void cutVoice (Voice& v, double seconds) noexcept;
    void updatePitch (Voice& v) noexcept;
    void updateBend() noexcept;
    void cutAllVoices() noexcept;
    void designVoice (Voice& v) noexcept;
    void designBell (Voice& v, double stretch) noexcept;
    void designPad (Voice& v) noexcept;
    void designShimmer (Voice& v) noexcept;
    void resetEnvelopes (Voice& v) noexcept;
    void moveVoice (Voice& v, int numSamples) noexcept;
    void configureMaster (const Patch& patch) noexcept;
    void followSpace (int numSamples, bool immediately) noexcept;
    EffectSettings effectSettings() const noexcept;
    double attackScale() const noexcept;
    double releaseScale() const noexcept;
    Voice* findSlot() noexcept;
    void render (float* left, float* right, int start, int numSamples) noexcept;
    void renderVoice (Voice& v, float* left, float* right, int numSamples) noexcept;

    SincInterpolator interpolator;
    const PadWaves& padWaves;
    std::array<Voice, slots> voices {};
    std::atomic<const Program*> pending { nullptr };
    std::atomic<const Program*> inUse { nullptr };
    const Program* current = nullptr;
    bool switchingProgram = false;

    Reverb reverb;
    EffectsRack effects;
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
    float limiterLevel = 0.0f;
    int limiterHold = 0;
    int limiterHoldSamples = 0;
    float limiterRelease = 0.999f;
    float smoothedGain = 0.0f;
    float smoothedCutoff = 20000.0f;
    float toneMix = 0.0f;
    float toneMixStep = 1.0f / 256.0f;
    float smoothingCoefficient = 0.999f;
};
}
