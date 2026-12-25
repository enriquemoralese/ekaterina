#pragma once

#include "Drift.h"
#include "Filters.h"
#include "Patch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ekaterina
{
/** Saw and triangle tables with a quarter of an octave between limits, so no harmonic ever folds back. */
class SynthWaves
{
public:
    static constexpr int size = 8192;
    static constexpr double topHz = 19500.0;
    static constexpr std::array<int, 27> harmonicLimits { 1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256, 320, 384, 512, 768, 1024 };

    static const SynthWaves& shared();

    size_t levelFor (double hz, double sampleRate) const noexcept
    {
        const double top = std::min (topHz, 0.45 * sampleRate);
        size_t level = 0;
        while (level + 1 < harmonicLimits.size() && harmonicLimits[level + 1] * hz <= top)
            ++level;
        return level;
    }

    const float* sine() const noexcept { return triangleTables[0].data(); }
    const float* triangle (size_t level) const noexcept { return triangleTables[level].data(); }
    const float* saw (size_t level) const noexcept { return sawTables[level].data(); }

    static float read (const float* table, uint32_t phase) noexcept
    {
        const uint32_t index = phase >> 19;
        const float fraction = float (phase & 0x7FFFFu) * (1.0f / 524288.0f);
        return table[index] + (table[index + 1] - table[index]) * fraction;
    }

private:
    SynthWaves();

    std::array<std::vector<float>, harmonicLimits.size()> sawTables;
    std::array<std::vector<float>, harmonicLimits.size()> triangleTables;
};

/** Attack, decay, sustain and release with the curves of a charging capacitor. */
class ContourEnvelope
{
public:
    void configure (const Patch::Contour& shape, double attackScale, double sampleRate) noexcept
    {
        fs = sampleRate;
        attackStep = 1.0f - float (std::exp (-std::log (overshoot / (overshoot - 1.0)) / std::max (1.0, shape.attack * attackScale * fs)));
        decayStep = 1.0f - fall (shape.decay);
        sustain = shape.sustain;
        rounding = 1.0f - float (std::exp (-1.0 / (0.0004 * fs)));
    }

    void reset() noexcept
    {
        level = 0.0f;
        shown = 0.0f;
        ending = false;
        stage = Stage::idle;
    }

    /** Opens from wherever the level is, so a voice that still sounds does not jump. */
    void start() noexcept
    {
        ending = false;
        stage = Stage::attack;
    }

    void release (double seconds) noexcept
    {
        if (stage == Stage::idle || stage == Stage::cut)
            return;
        releaseFactor = fall (seconds);
        stage = Stage::release;
    }

    void cut (double seconds) noexcept
    {
        if (stage == Stage::idle)
            return;
        cutStep = std::max (level, 1.0e-6f) / float (std::max (1.0, seconds * fs));
        stage = Stage::cut;
    }

    inline float next() noexcept
    {
        switch (stage)
        {
            case Stage::attack:
                level += (float (overshoot) - level) * attackStep;
                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::decay;
                }
                break;
            case Stage::decay:
                level += (sustain - level) * decayStep;
                if (level < silent && sustain < silent)
                    finish();
                break;
            case Stage::release:
                level *= releaseFactor;
                if (level < silent)
                    finish();
                break;
            case Stage::cut:
                level -= cutStep;
                if (level <= 0.0f)
                    finish();
                break;
            case Stage::idle: break;
        }
        shown += (level - shown) * rounding;
        if (ending && shown < 1.0e-5f)
            reset();
        return shown;
    }

    bool isActive() const noexcept { return stage != Stage::idle; }
    bool isCut() const noexcept { return stage == Stage::cut; }

private:
    enum class Stage { idle, attack, decay, release, cut };

    static constexpr double overshoot = 1.25;
    static constexpr float silent = 1.0e-4f;

    /** The level has arrived; the rounded one that is heard still has a few samples to go. */
    void finish() noexcept
    {
        level = 0.0f;
        ending = true;
    }

    float fall (double seconds) const noexcept { return float (std::exp (std::log (1.0e-3) / std::max (1.0, seconds * fs))); }

    double fs = 48000.0;
    float level = 0.0f;
    float shown = 0.0f;
    float rounding = 1.0f;
    float attackStep = 1.0f;
    float decayStep = 0.0f;
    float sustain = 1.0f;
    float releaseFactor = 0.0f;
    float cutStep = 1.0f;
    bool ending = false;
    Stage stage = Stage::idle;
};

/** Four one-pole stages inside one resonant loop solved without delay, with the transistor curve at its input. */
class Ladder
{
public:
    static constexpr float mostFeedback = 3.9f;

    void reset() noexcept { state.fill (0.0f); }

    static float coefficient (double cutoffHz, double sampleRate) noexcept { return float (std::tan (M_PI * std::clamp (cutoffHz, 16.0, 0.42 * sampleRate) / sampleRate)); }

    inline float process (float x, float g, float feedback, float drive) noexcept
    {
        const float down = 1.0f / (1.0f + g);
        const float share = g * down;
        const float held = down * (state[3] + share * (state[2] + share * (state[1] + share * state[0])));
        const float square = share * share;
        float u = (x * (1.0f + 0.5f * feedback) - feedback * held) / (1.0f + feedback * square * square);
        if (drive > 0.0f)
            u = curve (u * drive) / drive;
        for (auto& s : state)
        {
            const float v = (u - s) * share;
            u = v + s;
            s = u + v;
        }
        return u;
    }

private:
    static float curve (float x) noexcept
    {
        const float limited = std::clamp (x, -4.97f, 4.97f);
        const float square = limited * limited;
        return limited * (135135.0f + square * (17325.0f + square * (378.0f + square))) / (135135.0f + square * (62370.0f + square * (3150.0f + 28.0f * square)));
    }

    std::array<float, 4> state {};
};

/** One note of the analog layer: three drifting oscillators in unison, a ladder filter with its own envelope, a voice shape and a sub that stays in the middle. */
class SynthVoice
{
public:
    static constexpr int oscillators = 3;
    static constexpr int mostUnison = 5;
    static constexpr int block = 32;

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        amplitude.reset();
        contour.reset();
    }

    bool isActive() const noexcept { return amplitude.isActive(); }
    bool isCut() const noexcept { return amplitude.isCut(); }
    void stop() noexcept { amplitude.reset(); }
    void cut (double seconds) noexcept { amplitude.cut (seconds); }

    void release (const Patch& patch, double scale) noexcept
    {
        amplitude.release (patch.ampEnv.release * scale);
        contour.release (patch.filterEnv.release * scale);
    }

    void releaseWithin (double seconds) noexcept { amplitude.release (seconds); }

    /** Opens the envelopes again, and with them the pitch hit and the wait of the vibrato, without touching the phases. */
    void strikeAgain (float velocityGain, float velocity) noexcept
    {
        age = 0.0;
        levelGoal = velocityGain;
        touch = velocity;
        amplitude.start();
        contour.start();
    }

    void start (const Patch& patch, float velocityGain, float velocity, double fundamentalHz, uint32_t seed, double attackScale) noexcept;
    void retune (double fundamentalHz) noexcept { hz = fundamentalHz; }
    void render (const Patch& patch, float* left, float* right, int numSamples) noexcept;

private:
    struct Line
    {
        double ratio = 1.0;
        uint32_t phase = 0;
        uint32_t step = 0;
        float left = 0.0f;
        float right = 0.0f;
    };

    struct Oscillator
    {
        std::array<Line, mostUnison> line;
        Drift drift;
        size_t level = 0;
        uint32_t offset = 0;
        bool fresh = true;
    };

    void renderOscillator (Oscillator&, const Patch::Oscillator&, double pitch, float width, float* left, float* right, int numSamples, double cents) noexcept;

    double fs = 48000.0;
    double hz = 440.0;
    double age = 0.0;
    std::array<Oscillator, oscillators> oscillator;
    int unison = 1;
    float unisonGain = 1.0f;
    ContourEnvelope amplitude;
    ContourEnvelope contour;
    std::array<Ladder, 2> ladder;
    std::array<StateVariableFilter, 6> formant;
    Drift cutoffDrift;
    Drift vowelDrift;
    Noise noise;
    float coefficientNow = 0.0f;
    float feedbackNow = 0.0f;
    float levelNow = 0.0f;
    float levelGoal = 1.0f;
    float touch = 0.8f;
    uint32_t subPhase = 0;
    uint32_t subStep = 0;
    double pulseCycles = 0.0;
    double vibratoCycles = 0.0;
    double vibratoRate = 1.0;
    bool fresh = true;
};
}
