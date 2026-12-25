#include "Synth.h"

namespace ekaterina
{
namespace
{
constexpr double cycle = 4294967296.0;
constexpr float layerLevel = 0.22f;
constexpr std::array<double, 5> vowelPlaces { 0.0, 0.25, 0.5, 0.75, 1.0 };
constexpr std::array<std::array<double, 3>, 5> vowels { { { 370.0, 950.0, 2670.0 }, { 540.0, 1000.0, 2750.0 }, { 850.0, 1320.0, 2900.0 }, { 610.0, 2150.0, 2950.0 }, { 340.0, 2650.0, 3300.0 } } };
constexpr std::array<double, 3> vowelResonance { 5.0, 8.0, 10.0 };
constexpr std::array<float, 3> vowelLevel { 0.40f, 0.24f, 0.13f };

float gainOf (float db) noexcept { return db <= silentDb ? 0.0f : std::pow (10.0f, db / 20.0f); }

double ratioOf (double cents) noexcept { return std::exp2 (cents / 1200.0); }

uint32_t stepOf (double frequencyHz, double sampleRate) noexcept { return uint32_t (std::min (frequencyHz / sampleRate, 0.49) * cycle); }

double vowelHz (size_t formant, double place) noexcept
{
    size_t next = 1;
    while (next + 1 < vowelPlaces.size() && place > vowelPlaces[next])
        ++next;
    const double part = std::clamp ((place - vowelPlaces[next - 1]) / (vowelPlaces[next] - vowelPlaces[next - 1]), 0.0, 1.0);
    return vowels[next - 1][formant] * std::pow (vowels[next][formant] / vowels[next - 1][formant], part);
}

std::vector<float> table (int harmonics, bool triangle)
{
    std::vector<float> values (size_t (SynthWaves::size + 1));
    for (int i = 0; i < SynthWaves::size; ++i)
    {
        double sum = 0.0;
        for (int k = 1; k <= harmonics; k += triangle ? 2 : 1)
        {
            const double wave = std::sin (2.0 * M_PI * double ((int64_t (k) * i) % SynthWaves::size) / SynthWaves::size);
            sum += triangle ? (k % 4 == 1 ? 1.0 : -1.0) * wave / (double (k) * k) : wave / k;
        }
        values[size_t (i)] = float (sum * (harmonics == 1 && triangle ? 1.0 : triangle ? 8.0 / (M_PI * M_PI) : 2.0 / M_PI));
    }
    values.back() = values.front();
    return values;
}
}

SynthWaves::SynthWaves()
{
    for (size_t i = 0; i < harmonicLimits.size(); ++i)
    {
        sawTables[i] = table (harmonicLimits[i], false);
        triangleTables[i] = table (std::min (harmonicLimits[i], 128), true);
    }
}

const SynthWaves& SynthWaves::shared()
{
    static const SynthWaves waves;
    return waves;
}

void SynthVoice::start (const Patch& patch, float velocityGain, float velocity, double fundamentalHz, uint32_t seed, double attackScale) noexcept
{
    const auto& s = patch.synth;
    hz = fundamentalHz;
    age = 0.0;
    fresh = true;
    levelGoal = velocityGain;
    levelNow = velocityGain;
    touch = velocity;
    noise.seed (seed);
    for (int i = 0; i < 4; ++i)
        noise.next();
    unison = std::clamp (int (std::lround (s.unison)), 1, mostUnison);
    unisonGain = 1.0f / std::sqrt (float (unison));
    for (size_t o = 0; o < oscillator.size(); ++o)
    {
        auto& target = oscillator[o];
        target.fresh = true;
        target.drift.start (seed + 0x9E3779B9u * uint32_t (o + 1), 2.5 + 0.7 * double (o), fs);
        const float lean = o == 0 ? 0.0f : o == 1 ? 0.35f : -0.35f;
        for (int u = 0; u < unison; ++u)
        {
            auto& line = target.line[size_t (u)];
            const double place = unison == 1 ? 0.0 : 2.0 * u / (unison - 1) - 1.0;
            constexpr std::array<double, mostUnison> uneven { 1.0, 0.93, 1.0, 1.06, 0.97 };
            line.ratio = ratioOf (0.5 * s.unisonCents * place * uneven[size_t (u)]);
            const uint32_t loose = uint32_t ((noise.next() + 1.0f) * 2147480000.0f);
            line.phase = s.freePhase > 0.5f || unison > 1 ? loose : 0u;
            const float side = unison == 1 ? lean : float (place) * (o % 2 == 0 ? 1.0f : -1.0f);
            const float angle = float (M_PI_4) * (1.0f + std::clamp (side * s.width, -1.0f, 1.0f));
            line.left = std::cos (angle) * float (M_SQRT2);
            line.right = std::sin (angle) * float (M_SQRT2);
        }
    }
    for (auto& f : ladder)
        f.reset();
    for (auto& f : formant)
        f.reset();
    cutoffDrift.start (seed ^ 0x51F15EEDu, patch.ladder.motionSeconds, fs);
    vowelDrift.start (seed ^ 0x7A11DEEDu, 0.8 * patch.ladder.motionSeconds, fs);
    subPhase = 0;
    subStep = 0;
    pulseCycles = 0.5 * double (noise.next());
    vibratoCycles = 0.0;
    vibratoRate = 1.0 + 0.06 * double (noise.next());
    amplitude.reset();
    contour.reset();
    amplitude.configure (patch.ampEnv, attackScale, fs);
    contour.configure (patch.filterEnv, 1.0, fs);
    amplitude.start();
    contour.start();
}

void SynthVoice::renderOscillator (Oscillator& o, const Patch::Oscillator& p, double pitch, float width, float* left, float* right, int numSamples, double cents) noexcept
{
    const auto& waves = SynthWaves::shared();
    const double tuned = pitch * std::exp2 (double (p.semitones) / 12.0) * ratioOf (double (p.cents) + cents);
    const size_t wanted = waves.levelFor (tuned, fs);
    const size_t before = o.fresh ? wanted : o.level;
    const float shape = std::clamp (p.wave, 0.0f, 3.0f);
    const float second = std::max (0.0f, shape - 2.0f);
    const float gain = p.level * unisonGain * (1.0f - 0.3f * second);
    const auto offset = uint32_t (double (std::clamp (width, 0.03f, 0.97f)) * cycle);
    const auto first = [&] (size_t level) { return shape < 1.0f ? waves.sine() : shape < 2.0f ? waves.triangle (level) : waves.saw (level); };
    const auto other = [&] (size_t level) { return shape < 1.0f ? waves.triangle (level) : waves.saw (level); };
    const uint32_t offsetFrom = o.fresh ? offset : o.offset;
    const auto offsetStep = uint32_t (int32_t (offset - offsetFrom) / numSamples);
    o.offset = offsetFrom + offsetStep * uint32_t (numSamples);
    const float mix = shape < 1.0f ? shape : shape < 2.0f ? shape - 1.0f : 0.0f;
    const float perSample = 1.0f / float (numSamples);

    for (int u = 0; u < unison; ++u)
    {
        auto& line = o.line[size_t (u)];
        const uint32_t goal = stepOf (tuned * line.ratio, fs);
        uint32_t step = o.fresh ? goal : line.step;
        const auto change = int32_t ((int64_t (goal) - int64_t (step)) / numSamples);
        const auto add = [&] (size_t level, float from, float to)
        {
            const float* a = first (level);
            const float* b = other (level);
            uint32_t phase = line.phase;
            uint32_t moving = step;
            uint32_t apart = offsetFrom;
            const float slope = (to - from) * perSample;
            float fade = from;
            for (int i = 0; i < numSamples; ++i)
            {
                float value = SynthWaves::read (a, phase);
                if (mix > 0.0f)
                    value += mix * (SynthWaves::read (b, phase) - value);
                if (second > 0.0f)
                {
                    apart += offsetStep;
                    value -= second * SynthWaves::read (a, phase + apart);
                }
                moving += uint32_t (change);
                phase += moving;
                fade += slope;
                value *= gain * fade;
                left[i] += value * line.left;
                right[i] += value * line.right;
            }
            return phase;
        };
        uint32_t reached = 0;
        if (before == wanted)
            reached = add (wanted, 1.0f, 1.0f);
        else
        {
            add (before, 1.0f, 0.0f);
            reached = add (wanted, 0.0f, 1.0f);
        }
        line.phase = reached;
        line.step = step + uint32_t (change * numSamples);
    }
    o.level = wanted;
    o.fresh = false;
}

void SynthVoice::render (const Patch& patch, float* left, float* right, int numSamples) noexcept
{
    const auto& s = patch.synth;
    const auto& f = patch.ladder;
    const double seconds = double (numSamples) / fs;
    std::fill (left, left + numSamples, 0.0f);
    std::fill (right, right + numSamples, 0.0f);

    double shared = 0.0;
    if (s.pitchEnv != 0.0f)
        shared += 100.0 * double (s.pitchEnv) * std::exp (-5.0 * age / std::max (0.001, double (s.pitchTime)));
    if (s.vibratoCents > 0.0f)
    {
        vibratoCycles += seconds * double (s.vibratoHz) * vibratoRate;
        const double arrived = std::clamp ((age - double (s.vibratoDelay)) / 0.6, 0.0, 1.0);
        shared += double (s.vibratoCents) * arrived * std::sin (2.0 * M_PI * vibratoCycles);
    }
    const double pitch = hz * ratioOf (shared);
    age += seconds;

    pulseCycles += seconds * double (s.pulseHz);
    const std::array<const Patch::Oscillator*, oscillators> source { &patch.osc1, &patch.osc2, &patch.osc3 };
    for (size_t o = 0; o < oscillator.size(); ++o)
    {
        const double drift = double (s.driftCents) * double (oscillator[o].drift.advance (numSamples));
        if (source[o]->level <= 0.0f)
            continue;
        const float sway = float (std::sin (2.0 * M_PI * (pulseCycles + 0.33 * double (o))));
        renderOscillator (oscillator[o], *source[o], pitch, s.pulseWidth + 0.4f * s.pulseMotion * sway, left, right, numSamples, drift);
    }
    if (s.noise > 0.0f)
        for (int i = 0; i < numSamples; ++i)
        {
            left[i] += s.noise * noise.next();
            right[i] += s.noise * noise.next();
        }

    std::array<float, block> opened {};
    for (int i = 0; i < numSamples; ++i)
        opened[size_t (i)] = contour.next();
    const float open = opened[size_t (numSamples - 1)];
    const double octaves = double (f.envOctaves * open) + double (f.keyTrack) * std::log2 (hz / 261.6256) + double (f.touch) * (double (touch) - 0.75) * 2.0
                           + double (f.motion) * double (cutoffDrift.advance (numSamples));
    const float coefficient = Ladder::coefficient (double (f.cutoffHz) * std::exp2 (octaves), fs);
    const float feedback = Ladder::mostFeedback * f.resonance;
    if (fresh)
    {
        coefficientNow = Ladder::coefficient (double (f.cutoffHz) * std::exp2 (octaves - double (f.envOctaves * open)), fs);
        feedbackNow = feedback;
        fresh = false;
    }
    const float perSample = 1.0f / float (numSamples);
    const float coefficientStep = (coefficient - coefficientNow) * perSample;
    const float feedbackStep = (feedback - feedbackNow) * perSample;
    const float drive = 1.6f * f.drive;
    for (int i = 0; i < numSamples; ++i)
    {
        coefficientNow += coefficientStep;
        feedbackNow += feedbackStep;
        left[i] = ladder[0].process (left[i], coefficientNow, feedbackNow, drive);
        right[i] = ladder[1].process (right[i], coefficientNow, feedbackNow, drive);
    }

    if (s.formant > 0.0f)
    {
        const double place = std::clamp (double (s.vowel + s.vowelEnv * open) + 0.15 * double (f.motion) * double (vowelDrift.advance (numSamples)), 0.0, 1.0);
        for (size_t i = 0; i < 3; ++i)
        {
            const double centre = vowelHz (i, place);
            formant[i].setup (i == 0 ? std::max (centre, pitch) : centre, fs, vowelResonance[i]);
            formant[i + 3].copyCoefficients (formant[i]);
        }
        const auto shaped = [this] (size_t side, float x)
        {
            float sum = 0.0f;
            for (size_t i = 0; i < 3; ++i)
                sum += 2.2f * vowelLevel[i] * formant[side + i].bandpass (x);
            return sum;
        };
        for (int i = 0; i < numSamples; ++i)
        {
            left[i] += s.formant * (shaped (0, left[i]) - left[i]);
            right[i] += s.formant * (shaped (3, right[i]) - right[i]);
        }
    }

    if (s.sub > 0.0f)
    {
        const auto& waves = SynthWaves::shared();
        const double low = pitch * std::exp2 (-double (std::lround (s.subOctave)));
        const uint32_t goal = stepOf (low, fs);
        if (subStep == 0)
            subStep = goal;
        const auto change = int32_t ((int64_t (goal) - int64_t (subStep)) / numSamples);
        const float* round = waves.triangle (std::min<size_t> (waves.levelFor (3.0 * low, fs), 6));
        for (int i = 0; i < numSamples; ++i)
        {
            const float pure = SynthWaves::read (waves.sine(), subPhase);
            const float value = s.sub * (pure + s.subShape * (0.55f * SynthWaves::read (waves.sine(), 2u * subPhase) + 0.35f * SynthWaves::read (round, 3u * subPhase)));
            subStep += uint32_t (change);
            subPhase += subStep;
            left[i] += value;
            right[i] += value;
        }
    }

    const float gain = layerLevel * gainOf (s.gainDb);
    const float levelFollow = 1.0f - float (std::exp (-1.0 / (0.004 * fs)));
    for (int i = 0; i < numSamples; ++i)
    {
        levelNow += (levelGoal - levelNow) * levelFollow;
        const float level = gain * levelNow * amplitude.next();
        left[i] *= level;
        right[i] *= level;
    }
}
}
