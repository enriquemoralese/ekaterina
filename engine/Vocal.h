#pragma once

#include "Interpolator.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ekaterina
{
struct MidiEvent;

enum class Vocal
{
    on,
    mode,
    slice,
    formant,
    tune,
    tape,
    speed,
    attack,
    release,
    doubling,
    whole,
    key,
    scale,
    seed,
    density,
    swing,
    level,
    fit,
    count
};

inline constexpr size_t vocalCount = size_t (Vocal::count);

struct VocalDescription
{
    const char* id;
    const char* name;
    float minimum;
    float maximum;
    float initial;
    bool stepped = false;
    bool logarithmic = false;
};

inline constexpr std::array<VocalDescription, vocalCount> vocalDescriptions { {
    { "vocalOn", "Samples", 0.0f, 2.0f, 0.0f, true },
    { "vocalMode", "Samples Mode", 0.0f, 2.0f, 0.0f, true },
    { "vocalSlice", "Sample", 0.0f, 255.0f, 0.0f, true },
    { "vocalFormant", "Formant", -12.0f, 12.0f, 0.0f },
    { "vocalTune", "Tune", 0.0f, 1.0f, 0.7f },
    { "vocalTape", "Tape Pitch", 0.0f, 1.0f, 0.0f, true },
    { "vocalSpeed", "Speed", 0.25f, 2.0f, 1.0f, false, true },
    { "vocalAttack", "Sample Attack", 0.001f, 0.5f, 0.003f, false, true },
    { "vocalRelease", "Sample Release", 0.01f, 3.0f, 0.12f, false, true },
    { "vocalDouble", "Double", 0.0f, 1.0f, 0.0f },
    { "vocalWhole", "Play Whole", 0.0f, 1.0f, 0.0f, true },
    { "vocalKey", "Key", 0.0f, 11.0f, 0.0f, true },
    { "vocalScale", "Scale", 0.0f, 2.0f, 2.0f, true },
    { "vocalSeed", "Chop", 0.0f, 9999.0f, 1.0f, true },
    { "vocalDensity", "Busy", 0.0f, 1.0f, 0.45f },
    { "vocalSwing", "Swing", 0.0f, 0.5f, 0.12f },
    { "vocalLevel", "Sample Level", -24.0f, 12.0f, 0.0f },
    { "vocalFit", "Fit to Tempo", 0.0f, 1.0f, 0.0f, true },
} };

/** A cut of a recording. Root is the MIDI pitch it is sung at, or negative when it has none. A melody of several notes takes C5 as its root, so that key plays it as it was sung. */
struct VocalSlice
{
    int start = 0;
    int end = 0;
    float root = -1.0f;
    bool melody = false;
    float gain = 1.0f;
    int loopStart = 0;
    int loopEnd = 0;
    int firstMark = 0;
    int lastMark = 0;
    std::string name;
};

struct PitchMark
{
    int at = 0;
    float period = 0.0f;
    float midi = -1.0f;
    float steady = -1.0f;
};

/** One recording with the pulses of the voice marked, and its cuts. A spoken one has no notes: C5 plays it exactly as it was recorded. */
struct VocalKit
{
    static constexpr int padding = 64;
    static constexpr int largest = 256;

    std::string name;
    double rate = 44100.0;
    int key = 0;
    int scale = 0;
    bool spoken = false;
    std::vector<float> audio;
    std::vector<float> soft;
    std::vector<PitchMark> marks;
    std::vector<VocalSlice> slices;

    int length() const noexcept { return int (audio.size()) - 2 * padding; }
};

struct VocalCut
{
    int start = 0;
    int end = 0;
    std::string name;
};

enum class VocalCutting
{
    notes,
    phrases
};

/** Reads the pitch and marks every pulse. Without cuts it finds them by itself. An empty slice list means nothing usable, or that it was cancelled. */
std::unique_ptr<VocalKit> analyseVocal (const std::vector<float>& mono, double rate, const std::vector<VocalCut>& cuts, const std::string& name, VocalCutting cutting = VocalCutting::notes,
                                        const std::function<bool()>& shouldCancel = {});

/** Takes the notes and loops out of a kit of speech. */
void leaveSpoken (VocalKit&) noexcept;

/** Speed that makes a cut last a whole number of half bars, or one beat when it is shorter than that. */
double paceToFit (double seconds, double bpm) noexcept;

/** Semitones from a kit's own key to another one, never more than six. */
int shiftToKey (const VocalKit&, int key, int scale) noexcept;

struct ChopStep
{
    int start = 0;
    float length = 1.0f;
    int slice = 0;
    float note = 60.0f;
    float formant = 0.0f;
    float level = 1.0f;
};

inline constexpr int chopSteps = 32;
inline constexpr int bankSize = 16;

struct ChopPattern
{
    std::array<ChopStep, chopSteps> steps {};
    int count = 0;
};

/** Two bars built from a few cuts, in key: the kit's own key when the scale is 2. The same seed always gives the same pattern. */
ChopPattern makeChop (const VocalKit&, int bank, int seed, float density, int key, int scale) noexcept;

/** The nearest note of the key to a pitch. Scale 0 is minor, 1 is major and 2 is every semitone. */
float nearestInKey (float midi, int key, int scale) noexcept;

/** Plays cuts of a voice. Pitch, time and formants move on their own: each pulse of the voice is a grain that is laid again. */
class VocalPlayer
{
public:
    static constexpr int voiceCount = 16;
    static constexpr int firstPad = 60;

    VocalPlayer();

    void prepare (double sampleRate) noexcept;
    void setKit (const VocalKit* next) noexcept { pending.store (next); }
    const VocalKit* kitInUse() const noexcept { return inUse.load(); }
    void setTransport (double bpm, double beat, bool rolling) noexcept;
    void setBendRange (float semitones) noexcept { bendRange = semitones; }
    /** True when something sounded in this block. */
    bool process (float* left, float* right, int numSamples, const MidiEvent* events, int numEvents) noexcept;
    /** Keeps up with the wheel and the pedal while the voice is not played. */
    void follow (const MidiEvent&) noexcept;
    void silence() noexcept;
    void releaseAll() noexcept;
    bool isIdle() const noexcept;

    float get (Vocal id) const noexcept { return values[size_t (id)].load (std::memory_order_relaxed); }
    void set (size_t index, float value) noexcept;
    void set (Vocal id, float value) noexcept { set (size_t (id), value); }

    /** Plays one whole cut as it was sung, whatever the mode. Safe from any thread. */
    void audition (int slice) noexcept { wanted.store (slice); }
    bool isWaiting() const noexcept { return wanted.load() >= 0; }

    int shownSlice() const noexcept { return slicePlaying.load (std::memory_order_relaxed); }
    float shownPlace() const noexcept { return placePlaying.load (std::memory_order_relaxed); }
    float shownStep() const noexcept { return stepPlaying.load (std::memory_order_relaxed); }

private:
    struct Grain
    {
        bool active = false;
        double centre = 0.0;
        double place = 0.0;
        double step = 1.0;
        double half = 1.0;
        float gain = 0.0f;
    };

    struct Singer
    {
        std::array<Grain, 24> grains {};
        double position = 0.0;
        double direction = 1.0;
        double untilNext = 0.0;
        double wait = 0.0;
        double detune = 0.0;
        double formant = 0.0;
        int mark = 0;
        float left = 1.0f;
        float right = 1.0f;
        bool finished = false;
        bool untouched = false;
        double leaving = 0.0;
        float farewell = 0.0f;
    };

    struct Voice
    {
        bool active = false;
        bool released = false;
        bool loops = false;
        int key = -1;
        int slice = 0;
        double note = 60.0;
        double formant = 0.0;
        float gain = 1.0f;
        float envelope = 0.0f;
        float releaseStep = 0.0f;
        double remaining = -1.0;
        uint64_t order = 0;
        int singers = 1;
        std::array<Singer, 3> singer {};
    };


    void handle (const MidiEvent&) noexcept;
    void noteOn (int note, int velocity) noexcept;
    void noteOff (int note) noexcept;
    void sing (int key, int slice, double note, double formant, float level, double seconds, bool choke) noexcept;
    void fade (Voice&, double seconds) noexcept;
    void stopPattern() noexcept;
    void letGo (Voice&) noexcept;
    void renderVoice (Voice&, float* left, float* right, int numSamples) noexcept;
    void layGrain (Voice&, Singer&) noexcept;
    float readTape (Voice&, Singer&) noexcept;
    double pace (const VocalSlice&) const noexcept;
    bool isUntouched (const Voice&, const Singer&) const noexcept;
    void runPattern (int numSamples) noexcept;
    void refreshPattern() noexcept;

    std::array<std::atomic<float>, vocalCount> values {};
    SincInterpolator interpolator;
    std::array<Voice, voiceCount> voices {};
    std::atomic<const VocalKit*> pending { nullptr };
    std::atomic<const VocalKit*> inUse { nullptr };
    const VocalKit* kit = nullptr;
    double fs = 48000.0;
    double bend = 0.0;
    double wheel = 0.0;
    float bendRange = 2.0f;
    double tempo = 124.0;
    double songBeat = 0.0;
    bool rolling = false;
    bool pedal = false;
    uint64_t counter = 0;
    std::array<int, 16> held {};
    int heldCount = 0;
    double patternBeat = 0.0;
    bool patternRuns = false;
    double patternPlace = 0.0;
    int64_t patternStep = 0;
    ChopPattern pattern;
    std::array<int, 4> patternFor { -1, -1, -1, -1 };
    const VocalKit* patternKit = nullptr;
    float patternDensity = -1.0f;
    float levelNow = 1.0f;
    std::array<std::array<double, 2>, 2> lowCut {};
    std::atomic<int> wanted { -1 };
    std::atomic<int> slicePlaying { -1 };
    std::atomic<float> placePlaying { 0.0f };
    std::atomic<float> stepPlaying { -1.0f };
};
}
