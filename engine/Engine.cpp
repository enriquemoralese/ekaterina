#include "Engine.h"
#include "Denormals.h"

#include "Tuning.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ekaterina
{
namespace
{
constexpr double stealCutSeconds = 0.006;
constexpr double switchCutSeconds = 0.010;
constexpr double repeatReleaseSeconds = 0.12;
constexpr double monoCutSeconds = 0.03;
constexpr double sampleEndFadeSeconds = 0.005;
constexpr float partialSilence = 1.0e-6f;
constexpr int maxBodyPartials = 24;
constexpr double feltBypassFraction = 0.45;
constexpr double feltBypassHz = 18000.0;
constexpr double maxPairBeatHz = 0.8;
constexpr int maxHaloHarmonics = 8;
constexpr int bodyDriftInterval = 256;
constexpr double moveSeconds = 0.02;
constexpr double surfaceHz = 20000.0;
constexpr double bottomHz = 180.0;
constexpr float washedSeconds = 6.0f;
constexpr float drownedDry = 0.65f;

struct BellMode
{
    double ratio;
    float amplitude;
    float decay;
};

constexpr std::array<BellMode, 9> darkModes { {
    { 0.5, 1.0f, 1.0f }, { 1.0, 1.0f, 0.9f }, { 1.19, 0.22f, 0.5f }, { 1.5, 0.12f, 0.4f }, { 2.0, 0.42f, 0.45f },
    { 2.51, 0.08f, 0.22f }, { 3.01, 0.10f, 0.2f }, { 4.1, 0.05f, 0.12f }, { 5.43, 0.03f, 0.07f },
} };

constexpr std::array<BellMode, 9> glassModes { {
    { 0.5, 0.35f, 0.6f }, { 1.0, 1.0f, 1.0f }, { 2.0, 0.5f, 0.8f }, { 2.76, 0.07f, 0.18f }, { 3.0, 0.16f, 0.5f },
    { 4.0, 0.2f, 0.45f }, { 5.4, 0.05f, 0.1f }, { 6.0, 0.05f, 0.3f }, { 8.0, 0.04f, 0.2f },
} };

constexpr std::array<double, 6> shimmerRatios { 2.0, 3.0, 4.0, 6.0, 8.0, 12.0 };

uint32_t phaseStep (double frequencyHz, double sampleRate) noexcept
{
    return uint32_t (std::min (frequencyHz / sampleRate, 0.49) * 4294967296.0);
}

constexpr double slowAttackCurve = 0.3;

float finiteOrZero (float x) noexcept { return std::isfinite (x) ? x : 0.0f; }

float smoothLevel (float x) noexcept { return x * x * (3.0f - 2.0f * x); }

float dbToGain (float db) noexcept { return db <= silentDb ? 0.0f : std::pow (10.0f, db / 20.0f); }

double inharmonicity (int note) noexcept
{
    return std::clamp (std::pow (10.0, -3.5 + 0.04 * (note - 60)), 1.5e-4, 6.0e-3);
}

double stretchedRatio (double harmonic, double b) noexcept
{
    return harmonic * std::sqrt ((1.0 + b * harmonic * harmonic) / (1.0 + b));
}

double centsToRatio (double cents) noexcept { return std::exp2 (cents / 1200.0); }

double pairSpread (double cents, double partialHz, double beatLimitHz = maxPairBeatHz) noexcept
{
    const double half = centsToRatio (0.5 * cents);
    const double beatHz = partialHz * (half * half - 1.0);
    if (beatHz <= beatLimitHz)
        return half;
    return std::sqrt (1.0 + beatLimitHz / partialHz);
}

template <typename Sample>
inline void readZone (const SincInterpolator& interpolator, const SampleZone& zone, const Sample* const* data, int64_t base, float fraction,
                      float gain, float& left, float& right) noexcept
{
    const float l = interpolator.read (data[0], base, fraction) * gain;
    if (zone.channels == 1)
    {
        left += l;
        right += l;
        return;
    }
    left += l;
    right += interpolator.read (data[1], base, fraction) * gain;
}

template <typename Sample>
inline void readMidSide (const SincInterpolator& interpolator, const SampleZone& zone, const Sample* const* data, int64_t base, float fraction,
                         double position, float gain, float& left, float& right) noexcept
{
    const float m = interpolator.read (data[0], base, fraction) * gain;
    const double sidePosition = position / double (zone.sideDecimation);
    const auto sideIndex = static_cast<int64_t> (sidePosition);
    float s = 0.0f;
    if (sideIndex < zone.sideLength() - 1)
        s = interpolator.read (data[1], sideIndex + interpolationMargin, float (sidePosition - double (sideIndex))) * gain * zone.sideScale;
    left += m + s;
    right += m - s;
}

template <typename Sample>
inline void readAny (const SincInterpolator& interpolator, const SampleZone& zone, const Sample* const* data, int64_t base, float fraction,
                     double position, float gain, float& left, float& right) noexcept
{
    if (zone.sideDecimation > 0)
        readMidSide (interpolator, zone, data, base, fraction, position, gain, left, right);
    else
        readZone (interpolator, zone, data, base, fraction, gain, left, right);
}
}

namespace
{
float storeChannel (const float* data, int64_t length, SampleFormat format, std::vector<int16_t>& pcm16, std::vector<float>& pcm32, uint32_t seed)
{
    const auto total = static_cast<std::size_t> (length + 2 * interpolationMargin);
    if (format == SampleFormat::float32)
    {
        pcm32.assign (total, 0.0f);
        std::copy (data, data + length, pcm32.begin() + interpolationMargin);
        return 1.0f;
    }
    float peak = 0.0f;
    for (int64_t i = 0; i < length; ++i)
        peak = std::max (peak, std::abs (data[i]));
    const float scale = peak > 0.0f ? peak / 32767.0f : 1.0f / 32768.0f;
    const float toInteger = 1.0f / scale;
    uint32_t state = seed;
    const auto uniform = [&state]
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float (state) * (1.0f / 4294967296.0f);
    };
    pcm16.assign (total, 0);
    for (int64_t i = 0; i < length; ++i)
    {
        const float dither = uniform() - uniform();
        const float v = std::round (data[i] * toInteger + dither);
        pcm16[size_t (i + interpolationMargin)] = static_cast<int16_t> (std::clamp (v, -32768.0f, 32767.0f));
    }
    return scale;
}
}

SampleZone makeZone (const float* const* channelData, int numChannels, int64_t length, double sampleRate, SampleFormat format)
{
    SampleZone z;
    z.sampleRate = sampleRate;
    z.channels = numChannels >= 2 ? 2 : 1;
    z.format = format;
    const auto total = static_cast<std::size_t> (length + 2 * interpolationMargin);
    float peak = 0.0f;
    for (int c = 0; c < z.channels; ++c)
        for (int64_t i = 0; i < length; ++i)
            peak = std::max (peak, std::abs (channelData[c][i]));

    if (format == SampleFormat::float32)
    {
        z.scale = 1.0f;
        for (int c = 0; c < z.channels; ++c)
        {
            z.pcm32[c].assign (total, 0.0f);
            std::copy (channelData[c], channelData[c] + length, z.pcm32[c].begin() + interpolationMargin);
        }
        return z;
    }

    z.scale = peak > 0.0f ? peak / 32767.0f : 1.0f / 32768.0f;
    const float toInteger = 1.0f / z.scale;
    uint32_t state = 0x2545F491u;
    const auto uniform = [&state]
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float (state) * (1.0f / 4294967296.0f);
    };
    for (int c = 0; c < z.channels; ++c)
    {
        z.pcm16[c].assign (total, 0);
        for (int64_t i = 0; i < length; ++i)
        {
            const float dither = uniform() - uniform();
            const float v = std::round (channelData[c][i] * toInteger + dither);
            z.pcm16[c][size_t (i + interpolationMargin)] = static_cast<int16_t> (std::clamp (v, -32768.0f, 32767.0f));
        }
    }
    return z;
}

SampleZone makeMidSideZone (const float* mid, int64_t midLength, const float* side, int64_t sideLength, double sampleRate, int sideDecimation,
                            float sideRelativeGain, SampleFormat format)
{
    SampleZone z;
    z.sampleRate = sampleRate;
    z.channels = 2;
    z.format = format;
    z.sideDecimation = std::max (1, sideDecimation);
    z.scale = storeChannel (mid, midLength, format, z.pcm16[0], z.pcm32[0], 0x2545F491u);
    const float sideScale = storeChannel (side, sideLength, format, z.pcm16[1], z.pcm32[1], 0x9E3779B9u);
    z.sideScale = sideScale * sideRelativeGain / z.scale;
    return z;
}

Engine::Engine() : padWaves (PadWaves::shared()) { SynthWaves::shared(); }

void Engine::prepare (double sampleRate)
{
    fs = sampleRate;
    for (auto& v : voices)
    {
        resetEnvelopes (v);
        v.note = -1;
    }
    reverb.prepare (fs);
    effects.prepare (fs);
    halfTime.prepare (fs);
    equalizer.prepare (fs);
    smoothingCoefficient = float (std::exp (-1.0 / (0.02 * fs)));
    residueCoefficient = float (std::exp (-1.0 / (0.002 * fs)));
    limiter.prepare (fs);
    convolver.reset();
    channelBend.fill (8192);
    heldCount = 0;
    toneMixStep = float (1.0 / (0.005 * fs));
    toneMix = parameters.tone.load() >= Parameters::toneRange.maximum - 1.0f ? 0.0f : 1.0f;
    residueLeft = 0.0f;
    residueRight = 0.0f;
    appliedBendRange = -1.0f;
    smoothedGain = wantedGain();
    smoothedCutoff = parameters.tone.load();
    for (auto& f : toneFilter)
        f.reset();
    if (current != nullptr)
        configureMaster (current->patch);
    idle = true;
}

void Engine::resetEnvelopes (Voice& v) noexcept
{
    for (auto* e : { &v.envelope, &v.haloEnvelope, &v.airEnvelope, &v.padEnvelope, &v.shimmerEnvelope, &v.fmEnvelope, &v.studioEnvelope })
    {
        *e = Envelope {};
        e->prepare (fs);
    }
    v.synth.prepare (fs);
}

float Engine::wantedGain() const noexcept { return dbToGain (parameters.volume.load()) * (current != nullptr ? dbToGain (current->patch.master.gainDb) : 1.0f); }

int Engine::activeVoices() const noexcept
{
    return int (std::count_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.isActive(); }));
}

void Engine::silenceAll() noexcept
{
    cutAllVoices();
}

void Engine::cutVoice (Voice& v, double seconds) noexcept
{
    v.envelope.cut (seconds);
    v.haloEnvelope.cut (seconds);
    v.airEnvelope.cut (seconds);
    v.padEnvelope.cut (seconds);
    v.shimmerEnvelope.cut (seconds);
    v.fmEnvelope.cut (seconds);
    v.studioEnvelope.cut (seconds);
    v.synth.cut (seconds);
}

void Engine::cutAllVoices() noexcept
{
    heldCount = 0;
    for (auto& v : voices)
    {
        cutVoice (v, switchCutSeconds);
        v.heldByPedal = false;
        v.keyReleased = true;
    }
}

double Engine::attackScale() const noexcept
{
    const float base = current != nullptr ? current->baseAttack : 0.0f;
    const double ratio = base > 0.0f ? double (parameters.attack.load()) / base : 1.0;
    return ratio > 1.0 ? std::pow (ratio, slowAttackCurve) : ratio;
}

double Engine::releaseScale() const noexcept
{
    const float base = current != nullptr ? current->baseRelease : 0.0f;
    return base > 0.0f ? double (parameters.release.load()) / base : 1.0;
}

void Engine::releaseVoice (Voice& v) noexcept
{
    const double knob = parameters.release.load();
    const float ownRelease = current != nullptr ? current->patch.sample.release : 0.0f;
    v.envelope.release (ownRelease > 0.0f ? double (ownRelease) * releaseScale() : knob);
    if (current != nullptr)
        v.synth.release (current->patch, releaseScale());
    for (auto& e : v.modEnvelope)
        e.release();
    const double studioRelease = current != nullptr && current->studio != nullptr ? current->studio->release : 0.0;
    v.studioEnvelope.release (studioRelease > 0.0 ? studioRelease * releaseScale() : knob);
    if (current == nullptr)
    {
        for (auto* e : { &v.haloEnvelope, &v.airEnvelope, &v.padEnvelope, &v.shimmerEnvelope, &v.fmEnvelope })
            e->release (knob);
        return;
    }
    const auto& patch = current->patch;
    const double scale = releaseScale();
    if (patch.fm.tailRings <= 0.5f)
        v.fmEnvelope.release (patch.fm.release * scale);
    if (patch.bell.gainDb > silentDb && patch.bell.tailRings > 0.5f)
    {
        v.padEnvelope.release (patch.pad.release * scale);
        if (patch.shimmer.sustain <= 0.0f)
            v.shimmerEnvelope.release (patch.shimmer.release * scale);
        return;
    }
    v.haloEnvelope.release (patch.halo.release * scale);
    v.airEnvelope.release (std::min (patch.air.decay, patch.halo.release) * scale);
    v.padEnvelope.release (patch.pad.release * scale);
    v.shimmerEnvelope.release (patch.shimmer.release * scale);
}

EffectSettings Engine::effectSettings() const noexcept
{
    const auto& p = parameters;
    EffectSettings s;
    s.drive = live (indexOf ("drive"), p.drive.load());
    s.driveTone = live (indexOf ("driveTone"), p.driveTone.load());
    s.lofi = live (indexOf ("lofi"), p.lofi.load());
    s.lofiGrit = live (indexOf ("lofiGrit"), p.lofiGrit.load());
    s.tape = live (indexOf ("tape"), p.tape.load());
    s.tapeAge = live (indexOf ("tapeAge"), p.tapeAge.load());
    s.chorus = live (indexOf ("chorus"), p.chorus.load());
    s.chorusRate = live (indexOf ("chorusRate"), p.chorusRate.load());
    s.echo = live (indexOf ("echo"), p.echo.load());
    s.echoTime = live (indexOf ("echoTime"), p.echoTime.load());
    s.echoRepeats = live (indexOf ("echoRepeats"), p.echoRepeats.load());
    s.pump = live (indexOf ("pump"), p.pump.load());
    s.pumpRate = live (indexOf ("pumpRate"), p.pumpRate.load());
    s.air = live (indexOf ("air"), p.air.load());
    s.width = live (indexOf ("width"), p.width.load());
    return s;
}

/** What was ringing when the song stopped keeps the move of that place, until everything is silent or a key is played. */
void Engine::followMoves (int numSamples, bool immediately) noexcept
{
    if (moves == nullptr)
        return;
    if (rollingNow)
        moveBar = (effects.beatNow() + 0.5 * numSamples * effects.tempo() / (60.0 * fs)) / moves->beatsPerBar.load (std::memory_order_relaxed);
    else if (immediately)
        moveBar = -1.0;
    const float share = float (1.0 - std::exp (-double (numSamples) / (moveSeconds * fs)));
    for (size_t i = 0; i < moveKinds; ++i)
    {
        const float goal = moves->amount (MoveKind (i), moveBar);
        inMove[i] = immediately || std::abs (goal - inMove[i]) < 1.0e-4f ? goal : inMove[i] + share * (goal - inMove[i]);
    }
}

/** In silence there is nothing to glide from: the next note begins with the move already there, and with nothing of the last one. */
void Engine::settleMoves (int numSamples) noexcept
{
    const float& wash = inMove[size_t (MoveKind::fullReverb)];
    const float before = wash;
    followMoves (numSamples, true);
    if (current != nullptr && (before > 0.0f || wash > 0.0f))
        followSpace (0, true);
    for (auto& side : water)
        for (auto& f : side)
            f.reset();
    waterMix = waterWanted();
    dryDrop = drownedDry * inMove[size_t (MoveKind::fullReverb)];
}

float Engine::waterWanted() const noexcept { return std::min (1.0f, inMove[size_t (MoveKind::underwater)] / 0.03f); }

/** The highs go away as when the head goes under water: four poles that come down. */
void Engine::sink (float* left, float* right, int numSamples) noexcept
{
    const float deep = inMove[size_t (MoveKind::underwater)];
    if (deep <= 0.0f)
    {
        if (waterMix > 0.0f)
            for (auto& side : water)
                for (auto& f : side)
                    f.reset();
        waterMix = 0.0f;
        return;
    }
    const double cutoff = surfaceHz * std::pow (bottomHz / surfaceHz, double (deep));
    for (auto& side : water)
    {
        side[0].setup (cutoff, fs, 0.5412);
        side[1].setup (cutoff, fs, 1.3066);
    }
    if (waterMix <= 0.0f)
        for (int i = 0; i < 2; ++i)
        {
            water[0][size_t (i)].settle (left[0]);
            water[1][size_t (i)].settle (right[0]);
        }
    const float from = waterMix;
    waterMix = waterWanted();
    const float step = (waterMix - from) / float (numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const float mix = from + step * float (i + 1);
        left[i] += mix * (water[0][1].lowpass (water[0][0].lowpass (left[i])) - left[i]);
        right[i] += mix * (water[1][1].lowpass (water[1][0].lowpass (right[i])) - right[i]);
    }
}

/** The reverb of the sound, taken towards its top by the song. */
float Engine::washed (float mix) const noexcept
{
    const float wash = inMove[size_t (MoveKind::fullReverb)];
    return wash > 0.0f ? mix + wash * (1.0f - mix) : mix;
}

void Engine::followSpace (int numSamples, bool immediately) noexcept
{
    const auto& preset = current->patch.reverb;
    const float knobMix = parameters.space.load();
    const float knobLength = parameters.spaceLength.load();
    const bool convolved = pendingSpace.load (std::memory_order_relaxed) != nullptr;
    const float mix = convolved ? 0.0f : washed (live (indexOf ("space"), knobMix >= 0.0f ? knobMix : preset.mix));
    const float still = live (indexOf ("spaceLength"), knobLength > 0.0f ? knobLength : preset.decay);
    const float wash = inMove[size_t (MoveKind::fullReverb)];
    const float length = wash > 0.0f && still < washedSeconds ? still * std::pow (washedSeconds / still, wash) : still;
    if (immediately)
    {
        liveSpace = preset;
        liveSpace.mix = mix;
        liveSpace.decay = length;
        reverb.configure (liveSpace);
        return;
    }
    if (liveSpace.mix == mix && liveSpace.decay == length)
        return;
    const float c = float (1.0 - std::exp (-double (numSamples) / (0.04 * fs)));
    liveSpace.mix += c * (mix - liveSpace.mix);
    liveSpace.decay += c * (length - liveSpace.decay);
    if (std::abs (liveSpace.mix - mix) < 5.0e-4f)
        liveSpace.mix = mix;
    if (std::abs (liveSpace.decay - length) < 5.0e-3f)
        liveSpace.decay = length;
    reverb.configure (liveSpace);
}

void Engine::configureMaster (const Patch& patch) noexcept
{
    for (int c = 0; c < 2; ++c)
    {
        highpass[size_t (c)].setHighpass (patch.eq.highpassHz, fs);
        lowShelf[size_t (c)].setShelf (false, patch.eq.lowShelfHz, patch.eq.lowShelfDb, fs);
        highShelf[size_t (c)].setShelf (true, patch.eq.highShelfHz, patch.eq.highShelfDb, fs);
        presence[size_t (c)].setPeak (patch.eq.presenceHz, patch.eq.presenceDb, patch.eq.presenceQ, fs);
        highpass[size_t (c)].reset();
        lowShelf[size_t (c)].reset();
        highShelf[size_t (c)].reset();
        presence[size_t (c)].reset();
    }
    sideHighpass.setHighpass (std::max (10.0f, patch.stereo.monoBelowHz), fs);
    sideHighpass.reset();
    degradeOn = Degrade::enabled (patch.degrade);
    ampOn = Amp::enabled (patch.amp);
    if (degradeOn)
        degrade.configure (patch.degrade, fs);
    if (ampOn)
        amp.configure (patch.amp, fs);
    followSpace (0, true);
    reverb.reset();
    convolver.reset();
    effects.snap (effectSettings());
    effects.reset();
    halfTime.reset();
    equalizer.reset();
}

void Engine::updateBend() noexcept
{
    bendPending = false;
    samplesUntilBend = internalBlock;
    appliedBendRange = parameters.bendRange.load();
    bendSemitones = (bendValue - 8192) / 8192.0 * appliedBendRange;
    for (auto& v : voices)
        if (v.isActive())
            updatePitch (v);
}

void Engine::process (float* left, float* right, int numSamples, const MidiEvent* events, int numEvents) noexcept
{
    const DenormalGuard denormals;
    std::fill (left, left + numSamples, 0.0f);
    std::fill (right, right + numSamples, 0.0f);

    const auto* requested = pending.load (std::memory_order_acquire);
    if (requested != current)
    {
        if (! switchingProgram)
        {
            silenceAll();
            switchingProgram = true;
        }
        if (activeVoices() == 0)
        {
            current = requested;
            switchingProgram = false;
            if (current != nullptr)
                configureMaster (current->patch);
            if (idle)
                smoothedGain = wantedGain();
            inUse.store (current, std::memory_order_release);
        }
    }

    if (parameters.bendRange.load() != appliedBendRange)
        updateBend();

    if (insertLeft == nullptr && numEvents == 0 && activeVoices() == 0 && reverb.isIdle() && convolver.isIdle() && effects.isIdle() && halfTime.isIdle() && equalizer.isIdle() && std::abs (residueLeft) + std::abs (residueRight) < 1.0e-7f)
    {
        if (! idle)
        {
            for (int c = 0; c < 2; ++c)
            {
                highpass[size_t (c)].reset();
                lowShelf[size_t (c)].reset();
                highShelf[size_t (c)].reset();
                presence[size_t (c)].reset();
                toneFilter[size_t (c)].reset();
            }
            sideHighpass.reset();
            degrade.reset();
            amp.reset();
            residueLeft = 0.0f;
            residueRight = 0.0f;
        }
        smoothedGain = wantedGain();
        modulateMaster (numSamples);
        settleMoves (numSamples);
        adoptSpace (numSamples);
        smoothedCutoff = live (indexOf ("tone"), parameters.tone.load());
        effects.snap (effectSettings());
        halfTime.rest (numSamples, parameters.get (Extra::halfTime), int (std::lround (parameters.get (Extra::halfTimeLength))), effects.beatNow(), effects.tempo(), rollingNow);
        equalizer.reset();
        effects.advanceBeats (numSamples);
        if (current != nullptr)
            followSpace (0, true);
        idle = true;
        return;
    }
    bool resting = idle && moves != nullptr;
    idle = false;

    int position = 0;
    int nextEvent = 0;
    while (position < numSamples)
    {
        while (nextEvent < numEvents && events[nextEvent].sample <= position)
            handleEvent (events[nextEvent++]);
        if (bendPending && samplesUntilBend <= 0)
            updateBend();

        int end = std::min (numSamples, position + internalBlock);
        if (nextEvent < numEvents)
            end = std::min (end, std::max (position + 1, events[nextEvent].sample));

        modulateMaster (end - position);
        if (resting)
            settleMoves (end - position);
        else
            followMoves (end - position, false);
        resting = resting && nextEvent == 0 && insertLeft == nullptr;
        adoptSpace (end - position);
        render (left, right, position, end - position);
        samplesUntilBend = std::max (0, samplesUntilBend - (end - position));
        position = end;
    }
    while (nextEvent < numEvents)
        handleEvent (events[nextEvent++]);
    setInsert (nullptr, nullptr);
}

void Engine::handleEvent (const MidiEvent& e) noexcept
{
    const int type = e.status & 0xF0;
    const int channel = e.status & 0x0F;
    const auto lane = size_t (usesChannels() ? channel : 0);
    if (type == 0x90 && e.data2 > 0)
    {
        keyPlayed();
        noteOn (e.data1, e.data2, channel);
    }
    else if (type == 0x80 || (type == 0x90 && e.data2 == 0))
        noteOff (e.data1, channel);
    else if (type == 0xB0 && e.data1 == 64)
        sustainPedal (e.data2 >= 64);
    else if (type == 0xB0 && (e.data1 == 120 || e.data1 == 123))
        silenceAll();
    else if (type == 0xB0 && e.data1 == 1)
        wheel = float (e.data2) / 127.0f;
    else if (type == 0xB0 && e.data1 == 74)
        channelSlide[lane] = float (e.data2) / 127.0f;
    else if (type == 0xD0)
        channelPressure[lane] = float (e.data1) / 127.0f;
    else if (type == 0xA0)
    {
        for (auto& v : voices)
            if (v.isActive() && v.note == e.data1 && ! v.keyReleased)
                v.pressure = float (e.data2) / 127.0f;
    }
    else if (type == 0xE0 && lane > 0)
        channelBend[lane] = (int (e.data2) << 7) | int (e.data1);
    else if (type == 0xE0)
    {
        bendValue = (int (e.data2) << 7) | int (e.data1);
        bendPending = true;
    }
}

void Engine::updatePitch (Voice& v) noexcept
{
    const double bend = bendSemitones + v.pitchOffset;
    v.fundamentalHz = tuning::frequencyHz (v.note, bend);
    for (auto* set : { &v.readers, &v.studioReaders })
        for (auto& r : *set)
        {
            if (r.zone == nullptr)
                continue;
            const double stretch = tuning::curveCents (v.note) - tuning::curveCents (r.zone->rootNote);
            const double semitones = (v.note - r.zone->rootNote) + (r.zone->centsCorrection + stretch) / 100.0 + bend;
            r.increment = std::exp2 (semitones / 12.0) * r.zone->sampleRate / fs;
        }
    v.strike.retune (v.fundamentalHz * v.driftRatio, fs);
    v.halo.retune (v.fundamentalHz * v.driftRatio, fs);
    v.subIncrement = phaseStep (v.fundamentalHz, fs);
    v.synth.retune (v.fundamentalHz);
    if (v.fm.isOn())
        v.fm.retune (v.fundamentalHz, fs);
    const bool hollow = current != nullptr && current->patch.pad.wave > 0.5f;
    v.padWaves = padWaves.view (v.fundamentalHz * (current != nullptr && current->patch.pad.octave > 0.0f ? 2.0 : 1.0), fs, hollow);
    for (auto& p : v.shimmer)
        p.increment = phaseStep (v.fundamentalHz * p.ratio, fs);
    if (current != nullptr && v.airGain > 0.0f)
    {
        const double q = current->patch.air.q;
        v.airFilters[0].setup (2.0 * v.fundamentalHz, fs, q);
        v.airFilters[1].setup (2.0 * v.fundamentalHz, fs, q);
        v.airFilters[2].setup (3.0 * v.fundamentalHz, fs, q);
        v.airFilters[3].setup (3.0 * v.fundamentalHz, fs, q);
    }
}

Engine::Voice* Engine::findSlot() noexcept
{
    int sounding = 0;
    for (const auto& v : voices)
        if (v.isActive() && ! v.isReleasing())
            ++sounding;

    if (sounding >= polyphony)
    {
        Voice* victim = nullptr;
        for (auto& v : voices)
            if (v.isActive() && ! v.isReleasing() && (victim == nullptr || v.order < victim->order))
                victim = &v;
        if (victim != nullptr)
        {
            cutVoice (*victim, stealCutSeconds);
            victim->keyReleased = true;
            victim->heldByPedal = false;
        }
    }

    for (auto& v : voices)
        if (! v.isActive())
            return &v;

    const auto loudness = [] (const Voice& v)
    {
        for (const auto& reader : v.readers)
            if (reader.position < 0.0)
                return std::numeric_limits<float>::max();
        return std::abs (v.lastLeft) + std::abs (v.lastRight);
    };
    Voice* quietest = &voices[0];
    for (auto& v : voices)
        if (loudness (v) < loudness (*quietest))
            quietest = &v;
    residueLeft += quietest->lastLeft;
    residueRight += quietest->lastRight;
    resetEnvelopes (*quietest);
    return quietest;
}

void Engine::designBell (Voice& v, double stretch) noexcept
{
    const auto& b = current->patch.bell;
    const float vel = float (v.velocity) / 127.0f;
    const double f1 = v.fundamentalHz;
    const double cutoff = (900.0 + 5200.0 * b.brightness) * (0.55 + 0.75 * vel) + 0.6 * f1;
    const double t60First = b.decay * std::pow (f1 / 261.6256, -0.35);
    const float level = dbToGain (b.gainDb) * 0.5f;
    for (int set = 0; set < 2; ++set)
    {
        const float share = set == 0 ? std::cos (float (M_PI_2) * b.material) : std::sin (float (M_PI_2) * b.material);
        if (share < 1.0e-3f)
            continue;
        const auto& modes = set == 0 ? darkModes : glassModes;
        for (size_t m = 0; m < modes.size(); ++m)
        {
            const auto& mode = modes[m];
            const double ratio = stretchedRatio (mode.ratio, stretch);
            const double hz = ratio * f1;
            const double damping = 1.0 / std::sqrt (1.0 + std::pow (hz / cutoff, 4.0));
            const float tone = mode.ratio < 1.0 ? b.hum : 1.0f;
            const float a = float (level * share * tone * mode.amplitude * damping);
            const double t60 = t60First * mode.decay / (1.0 + std::pow (hz / 5000.0, 2.0));
            const double detune = pairSpread (b.detuneCents, hz, b.beatHz);
            const bool flip = m % 2 == 1;
            const float near = mode.ratio <= 1.0 ? 0.74f : 0.85f;
            const float far = std::sqrt (1.0f - near * near);
            v.strike.add (ratio / detune, a, t60, flip ? far : near, flip ? near : far, f1, fs);
            v.strike.add (ratio * detune, a * 0.8f, t60 * 1.1, flip ? near : far, flip ? far : near, f1, fs);
        }
    }
}

void Engine::designPad (Voice& v) noexcept
{
    const auto& p = current->patch.pad;
    v.padGain = dbToGain (p.gainDb) * 0.3f;
    constexpr std::array<float, padOscillators> position { -1.0f, 1.0f, -0.6f, 0.6f, -0.2f, 0.2f };
    constexpr std::array<float, padOscillators> offset { -1.0f, 0.83f, 0.41f, -0.52f, -0.13f, 0.21f };
    Noise random;
    random.seed (noiseSeed += 0x9E3779B9u);
    for (int i = 0; i < 4; ++i)
        random.next();
    for (size_t i = 0; i < v.padOscillator.size(); ++i)
    {
        auto& o = v.padOscillator[i];
        const bool upper = i >= 4 && p.octave > 0.0f;
        o.ratio = centsToRatio (0.5 * p.detuneCents * offset[i]) * (upper ? 2.0 : 1.0);
        o.phase = uint32_t ((random.next() + 1.0f) * 2147480000.0f);
        const float angle = float (M_PI_4) * (1.0f + position[i] * p.width);
        o.left = std::cos (angle) * (upper ? p.octave : 1.0f);
        o.right = std::sin (angle) * (upper ? p.octave : 1.0f);
        o.pitch.start (noiseSeed += 0x9E3779B9u, 0.5 * p.motionSeconds, fs);
        o.increment = phaseStep (v.fundamentalHz * o.ratio, fs);
    }
    v.subPhase = 0;
    v.padCutoff.start (noiseSeed += 0x9E3779B9u, p.motionSeconds, fs);
    v.padShape.start (noiseSeed += 0x9E3779B9u, 1.4 * p.motionSeconds, fs);
    v.padMorph = p.shape;
    for (auto& f : v.padFilter)
        f.reset();
    for (auto& f : v.formant)
        f.reset();
    if (p.formant > 0.0f)
        v.vowelDrift.start (noiseSeed += 0x9E3779B9u, 0.8 * p.motionSeconds, fs);
    v.padEnvelope.start (p.attack * attackScale());
}

void Engine::designShimmer (Voice& v) noexcept
{
    const auto& s = current->patch.shimmer;
    v.shimmerGain = dbToGain (s.gainDb) * 0.3f;
    const double slope = 2.2 - 1.6 * s.brightness;
    Noise random;
    random.seed (noiseSeed += 0x9E3779B9u);
    for (int i = 0; i < 4; ++i)
        random.next();
    for (size_t i = 0; i < v.shimmer.size(); ++i)
    {
        auto& p = v.shimmer[i];
        const double ratio = shimmerRatios[i / 2];
        const double spread = pairSpread (3.0, ratio * v.fundamentalHz, 0.35);
        const bool leftSide = i % 2 == 0;
        p.ratio = leftSide ? ratio / spread : ratio * spread;
        p.amplitude = float (std::pow (ratio / 2.0, -slope));
        p.phase = uint32_t ((random.next() + 1.0f) * 2147480000.0f);
        const float side = ((i / 2) % 2 == 0) == leftSide ? -1.0f : 1.0f;
        const float angle = float (M_PI_4) * (1.0f + side * s.width);
        p.left = std::cos (angle);
        p.right = std::sin (angle);
        p.level = 0.0f;
        p.swell.start (noiseSeed += 0x9E3779B9u, s.motionSeconds * (0.8 + 0.1 * double (i % 5)), fs);
    }
    v.shimmerEnvelope.start (s.attack * attackScale(), s.sustain);
}

void Engine::moveVoice (Voice& v, int numSamples) noexcept
{
    if (current == nullptr)
        return;
    const auto& patch = current->patch;
    if (patch.bell.driftCents > 0.0f && (v.strike.size() > 0 || v.halo.size() > 0))
    {
        v.driftCountdown -= numSamples;
        if (v.driftCountdown <= 0)
        {
            v.driftRatio = centsToRatio (patch.bell.driftCents * v.bodyDrift.advance (bodyDriftInterval));
            const double drifted = v.fundamentalHz * v.driftRatio;
            v.strike.retune (drifted, fs);
            v.halo.retune (drifted, fs);
            v.driftCountdown += bodyDriftInterval;
        }
    }
    if (v.padGain > 0.0f && v.padEnvelope.isActive())
    {
        const auto& p = patch.pad;
        const double limit = std::min (PadWaves::topHz, 0.45 * fs);
        for (auto& o : v.padOscillator)
            o.increment = phaseStep (v.fundamentalHz * o.ratio * centsToRatio (p.driftCents * o.pitch.advance (numSamples)), fs);
        const double vel = double (v.velocity) / 127.0;
        const double octaves = 1.3 * p.motion * v.padCutoff.advance (numSamples) + 0.9 * (vel - 0.6) + 0.5 * std::log2 (v.fundamentalHz / 261.6256);
        const double cutoff = std::clamp (p.cutoffHz * std::exp2 (octaves), 60.0, limit);
        v.padFilter[0].setup (cutoff, fs, p.q);
        v.padFilter[1].setup (cutoff, fs, 0.6);
        v.padFilter[2].copyCoefficients (v.padFilter[0]);
        v.padFilter[3].copyCoefficients (v.padFilter[1]);
        v.padMorph = std::clamp (p.shape + 0.35f * p.motion * v.padShape.advance (numSamples), 0.0f, 1.0f);
        if (p.formant > 0.0f)
        {
            const double vowel = std::clamp (double (p.vowel) + 0.2 * p.motion * v.vowelDrift.advance (numSamples), 0.0, 1.0);
            constexpr std::array<double, 3> closed { 340.0, 820.0, 2500.0 };
            constexpr std::array<double, 3> open { 720.0, 1180.0, 2850.0 };
            constexpr std::array<double, 3> resonance { 4.0, 6.0, 9.0 };
            for (size_t i = 0; i < closed.size(); ++i)
            {
                const double centre = closed[i] * std::pow (open[i] / closed[i], vowel);
                const double hz = i == 0 ? std::max (centre, v.fundamentalHz) : centre;
                v.formant[i].setup (hz, fs, resonance[i]);
                v.formant[i + 3].copyCoefficients (v.formant[i]);
            }
        }
    }
    if (v.shimmerGain > 0.0f && v.shimmerEnvelope.isActive())
    {
        const float depth = patch.shimmer.motion;
        for (auto& s : v.shimmer)
        {
            const float swell = 0.5f * (1.0f + s.swell.advance (numSamples));
            const float audible = v.fundamentalHz * s.ratio > PadWaves::topHz ? 0.0f : s.amplitude;
            s.level = audible * (1.0f - depth + depth * swell * swell * 1.8f);
        }
    }
}

void Engine::designVoice (Voice& v) noexcept
{
    const auto& patch = current->patch;
    const float vel = float (v.velocity) / 127.0f;
    const double f1 = v.fundamentalHz;
    const double pitchFactor = f1 / 261.6256;

    const float spread = patch.stereo.spread;
    const float pan = std::clamp (float (v.note - 60) / 36.0f, -1.0f, 1.0f) * spread;
    const float angle = float (M_PI_4) * (1.0f + pan);
    v.panLeft = std::cos (angle);
    v.panRight = std::sin (angle);

    const SampleZone* bodyZone = v.readers[0].zone != nullptr ? v.readers[0].zone : v.readers[1].zone;
    const bool synthesizedInstrument = patch.bell.gainDb > silentDb || patch.pad.gainDb > silentDb || patch.shimmer.gainDb > silentDb || patch.fm.gainDb > silentDb || patch.synth.gainDb > silentDb;
    const double modelled = synthesizedInstrument ? 0.0 : inharmonicity (v.note);
    const double stretch = bodyZone != nullptr && bodyZone->inharmonicity > 0.0 ? bodyZone->inharmonicity : modelled;
    v.strike.clear();
    v.halo.clear();
    v.hammerLevel = 0.0f;
    v.airGain = 0.0f;
    v.haloGain = 0.0f;
    v.padGain = 0.0f;
    v.shimmerGain = 0.0f;
    v.driftCountdown = 0;
    v.driftRatio = 1.0;
    v.fm.clear();
    v.clickLevel = 0.0f;

    if (patch.fm.gainDb > silentDb)
    {
        v.fm.start (patch, vel, f1, fs);
        v.fmEnvelope.start (patch.fm.attack * attackScale());
        v.clickLevel = patch.fm.click * vel * vel * 0.2f * dbToGain (patch.fm.gainDb);
        v.clickDecay = float (std::exp (-1.0 / (0.006 * fs)));
        v.clickFilter.reset();
        v.clickFilter.setup (1200.0 + 2400.0 * vel, fs, 0.9);
        v.noise.seed (noiseSeed += 0x9E3779B9u);
    }

    if (patch.synth.gainDb > silentDb)
        v.synth.start (patch, v.velocityGain, vel, f1, noiseSeed += 0x9E3779B9u, attackScale());
    if (patch.bell.gainDb > silentDb)
    {
        designBell (v, stretch);
        v.bodyDrift.start (noiseSeed += 0x9E3779B9u, 1.1, fs);
    }
    if (patch.pad.gainDb > silentDb)
        designPad (v);
    if (patch.shimmer.gainDb > silentDb)
        designShimmer (v);

    const float bodyGain = dbToGain (patch.body.gainDb);
    if (bodyGain > 0.0f)
    {
        const auto& b = patch.body;
        const double bInharm = stretch;
        const double cutoff = std::max (1.05 * f1, (300.0 + 300.0 * vel * vel) * (0.5 + 2.0 * b.brightness));
        const double t60First = b.decay * 14.0 * std::pow (f1 / 55.0, -0.6);
        const double unison = centsToRatio (0.5 * b.unisonCents);
        std::array<double, maxBodyPartials> ratios {};
        std::array<float, maxBodyPartials> amps {};
        int count = 0;
        double energy = 0.0;
        for (int k = 1; k <= maxBodyPartials; ++k)
        {
            const double ratio = stretchedRatio (k, bInharm);
            const double fk = ratio * f1;
            if (fk > std::min (16000.0, 0.45 * fs))
                break;
            const double strike = std::abs (std::sin (M_PI * k * b.strikePosition));
            const double felt = 1.0 / std::sqrt (1.0 + std::pow (fk / cutoff, 8.0));
            const double a = strike * felt / std::pow (double (k), 0.7);
            if (a < 1.0e-3)
                continue;
            ratios[size_t (count)] = ratio;
            amps[size_t (count)] = float (a);
            energy += a * a;
            ++count;
        }
        const float norm = energy > 0.0 ? float (0.5 / std::sqrt (energy)) : 0.0f;
        for (int i = 0; i < count; ++i)
        {
            const double ratio = ratios[size_t (i)];
            const double fk = ratio * f1;
            const double kk = ratio;
            const double t60 = t60First / (1.0 + 0.08 * (kk - 1.0) + std::pow (fk / 2500.0, 2.0));
            const float a = amps[size_t (i)] * norm * bodyGain;
            v.strike.add (ratio / unison, a * (1.0f - b.aftersound), t60, v.panLeft, v.panRight, f1, fs);
            v.strike.add (ratio * unison, a * b.aftersound, 3.5 * t60, v.panLeft, v.panRight, f1, fs);
        }
        v.hammerLevel = b.hammer * std::pow (vel, 1.5f) * bodyGain * 0.25f;
        v.hammerDecay = float (std::exp (-1.0 / (0.012 * fs)));
        v.hammerFilter.reset();
        v.hammerFilter.setup (300.0 + 2500.0 * vel * vel, fs, 0.7);
    }

    const float glassGain = dbToGain (patch.glass.gainDb);
    if (glassGain > 0.0f)
    {
        const auto& g = patch.glass;
        const float level = glassGain * std::pow (vel, 1.3f) * 0.3f;
        const double t60 = g.decay * std::pow (pitchFactor, -0.3);
        constexpr std::array<float, 3> shape { 1.0f, 0.3f, 0.12f };
        for (int k = 0; k < 3; ++k)
        {
            const double ratio = stretchedRatio (g.ratio * (k + 1), stretch);
            const double detune = pairSpread (g.detuneCents, ratio * f1);
            const float a = level * shape[size_t (k)];
            v.strike.add (ratio / detune, a, t60, 0.8f, 0.6f, f1, fs);
            v.strike.add (ratio * detune, a, t60, 0.6f, 0.8f, f1, fs);
        }
    }

    const float haloGain = dbToGain (patch.halo.gainDb);
    if (haloGain > 0.0f)
    {
        const auto& h = patch.halo;
        const int harmonics = std::clamp (int (std::lround (h.harmonics)), 1, maxHaloHarmonics);
        std::array<float, maxHaloHarmonics> shape {};
        shape[0] = 1.0f;
        shape[1] = 0.1f + 0.5f * h.brightness;
        shape[2] = 0.3f * h.brightness;
        shape[3] = 0.15f * h.brightness;
        for (int k = 4; k < maxHaloHarmonics; ++k)
            shape[size_t (k)] = 0.15f * h.brightness * 16.0f / float ((k + 1) * (k + 1));
        float total = 0.0f;
        for (int k = 0; k < harmonics; ++k)
            total += shape[size_t (k)] * shape[size_t (k)];
        const float norm = 0.3f / std::sqrt (total);
        const float haloAngle = float (M_PI_4) * (1.0f - std::clamp (h.width, 0.0f, 1.0f));
        const float near = std::cos (haloAngle);
        const float far = std::sin (haloAngle);
        for (int k = 0; k < harmonics; ++k)
        {
            const float a = shape[size_t (k)] * norm;
            const double ratio = stretchedRatio (k + 1, stretch);
            const double detune = pairSpread (h.detuneCents, ratio * f1);
            v.halo.add (ratio / detune, a, 1000.0, near, far, f1, fs);
            v.halo.add (ratio * detune, a, 1000.0, far, near, f1, fs);
        }
        v.haloGain = haloGain;
        v.haloEnvelope.start (h.attack * attackScale(), h.sustain * std::pow (pitchFactor, -0.4));
    }

    const float airGain = dbToGain (patch.air.gainDb);
    if (airGain > 0.0f && 3.0 * f1 < 0.45 * fs)
    {
        v.airGain = airGain * std::pow (vel, 0.8f) * 0.5f;
        for (auto& f : v.airFilters)
            f.reset();
        v.noise.seed (noiseSeed += 0x9E3779B9u);
        v.airEnvelope.start (patch.air.attack, patch.air.decay * std::pow (pitchFactor, -0.3));
    }

    v.feltMix = 0.0f;
    if (patch.felt.enabled > 0.5f)
    {
        const auto& f = patch.felt;
        const double cutoff = std::max (double (f.minimumHz), f1 * f.softCutoff * std::pow (double (f.hardCutoff / f.softCutoff), double (vel)));
        if (cutoff < std::min (feltBypassHz, feltBypassFraction * fs))
            v.feltMix = 1.0f;
        v.feltLeft.reset();
        v.feltRight.reset();
        v.feltLeft.setup (cutoff, fs);
        v.feltRight.setup (cutoff, fs);
    }
}

namespace
{
struct Choice
{
    const SampleZone* low = nullptr;
    const SampleZone* high = nullptr;
    float highWeight = 0.0f;
};

Choice chooseZones (const SampleSet& set, int note, int velocity, int take) noexcept
{
    std::array<const SampleZone*, Engine::maxCandidates> candidates {};
    int count = 0;
    for (const auto& z : set.zones)
        if (note >= z.lowNote && note <= z.highNote && (z.take < 0 || z.take == take) && count < Engine::maxCandidates)
            candidates[size_t (count++)] = &z;
    if (count == 0)
        return {};
    std::sort (candidates.begin(), candidates.begin() + count, [] (const SampleZone* a, const SampleZone* b) { return a->velocityCentre() < b->velocityCentre(); });
    if (velocity >= candidates[size_t (count - 1)]->velocityCentre())
        return { candidates[size_t (count - 1)], nullptr, 0.0f };
    for (int i = 0; i + 1 < count; ++i)
    {
        const double c0 = candidates[size_t (i)]->velocityCentre();
        const double c1 = candidates[size_t (i + 1)]->velocityCentre();
        if (velocity >= c0 && velocity < c1)
            return { candidates[size_t (i)], candidates[size_t (i + 1)], float (std::clamp ((velocity - c0) / (c1 - c0), 0.0, 1.0)) };
    }
    return { candidates[0], nullptr, 0.0f };
}

/** Kept apart and never inlined: joined in one call, sine and cosine round differently and the old sounds would change. */
[[gnu::noinline]] float softerShare (float weight) noexcept { return std::cos (float (M_PI_2) * weight); }
[[gnu::noinline]] float louderShare (float weight) noexcept { return std::sin (float (M_PI_2) * weight); }

struct Wait
{
    double low = 0.0;
    double high = 0.0;
};

/** Seconds each take waits so both sound together. A layer alone waits its own time, and between two the wait moves from one to the other. */
Wait waitTogether (const Choice& body) noexcept
{
    if (body.low == nullptr || body.high == nullptr)
        return { body.low != nullptr ? body.low->waitSeconds : 0.0, 0.0 };
    const double lag = body.low->louderLagSeconds;
    const double weight = double (body.highWeight);
    const double low = std::max ({ 0.0, -lag, (1.0 - weight) * body.low->waitSeconds + weight * (body.high->waitSeconds - lag) });
    return { low, low + lag };
}
}

void Engine::forgetHeld (int note, int channel) noexcept
{
    int kept = 0;
    for (int i = 0; i < heldCount; ++i)
        if (held[size_t (i)].note != note || held[size_t (i)].channel != channel)
            held[size_t (kept++)] = held[size_t (i)];
    heldCount = kept;
}

void Engine::noteOn (int note, int velocity, int channel) noexcept
{
    if (current == nullptr || switchingProgram)
        return;
    if (bendPending)
        updateBend();
    forgetHeld (note, channel);
    const bool overlapping = heldCount > 0;
    if (heldCount == int (held.size()))
    {
        std::copy (held.begin() + 1, held.end(), held.begin());
        --heldCount;
    }
    held[size_t (heldCount++)] = { note, velocity, channel };
    startVoice (note, velocity, channel, overlapping);
}

void Engine::startVoice (int note, int velocity, int channel, bool overlapping) noexcept
{
    const auto& patch = current->patch;
    const bool mono = parameters.get (Extra::voiceMode) > 0.5f;
    if (mono && slideTo (note, velocity, channel, overlapping))
        return;
    if (mono)
        for (auto& v : voices)
            if (v.isActive() && ! v.isReleasing())
            {
                cutVoice (v, monoCutSeconds);
                v.keyReleased = true;
                v.heldByPedal = false;
            }

    const float human = parameters.get (Extra::human);
    const int turn = takes[size_t (note & 127)]++;
    double humanSemitones = 0.0;
    int borrowed = note;
    if (human > 0.0f)
    {
        constexpr std::array<int, 3> neighbour { 0, 3, -3 };
        borrowed = std::clamp (note + neighbour[size_t (turn % 3)], 0, 127);
        humanSemitones = 0.05 * double (human * humanNoise.next());
        velocity = std::clamp (velocity + int (std::lround (13.0f * human * humanNoise.next())), 1, 127);
    }
    Choice body;
    if (current->samples != nullptr && patch.sample.enabled > 0.5f)
    {
        body = chooseZones (*current->samples, borrowed, velocity, human > 0.0f ? turn % 2 : 0);
        if (body.low == nullptr && borrowed != note)
            body = chooseZones (*current->samples, note, velocity, 0);
    }

    for (auto& v : voices)
        if (v.isActive() && v.note == note && ! v.isReleasing())
        {
            v.envelope.release (repeatReleaseSeconds);
            v.haloEnvelope.release (std::max (repeatReleaseSeconds, double (patch.halo.release) * 0.5));
            v.airEnvelope.release (repeatReleaseSeconds);
            v.padEnvelope.release (std::max (repeatReleaseSeconds, double (patch.pad.release) * 0.5));
            v.shimmerEnvelope.release (std::max (repeatReleaseSeconds, double (patch.shimmer.release) * 0.5));
            v.fmEnvelope.release (std::max (repeatReleaseSeconds, double (patch.fm.tailRings) * 1.5));
            v.studioEnvelope.release (std::max (repeatReleaseSeconds, current->studio != nullptr ? 0.5 * current->studio->release : 0.0));
            v.synth.releaseWithin (std::max (repeatReleaseSeconds, 0.5 * double (patch.ampEnv.release)));
            v.keyReleased = true;
            v.heldByPedal = false;
        }

    Voice* v = findSlot();
    v->note = note;
    v->velocity = velocity;
    v->order = ++orderCounter;
    v->keyReleased = false;
    v->heldByPedal = false;
    v->lastLeft = 0.0f;
    v->lastRight = 0.0f;
    const float sampleGain = dbToGain (patch.sample.gainDb);
    v->readers[0] = { body.low, 0.0, 1.0, body.low != nullptr ? sampleGain * softerShare (body.highWeight) : 0.0f };
    v->readers[1] = { body.high, 0.0, 1.0, body.high != nullptr ? sampleGain * louderShare (body.highWeight) : 0.0f };
    if (patch.sample.aligned > 0.5f)
    {
        const auto wait = waitTogether (body);
        if (body.low != nullptr)
        {
            v->readers[0].position = -wait.low * body.low->sampleRate;
            v->readers[0].weight = sampleGain * (1.0f - body.highWeight);
        }
        if (body.high != nullptr)
        {
            v->readers[1].position = -wait.high * body.high->sampleRate;
            v->readers[1].weight = sampleGain * body.highWeight;
        }
    }
    v->studioReaders = {};
    v->channel = channel;
    v->pressure = 0.0f;
    v->age = 0.0;
    v->lfoCycles = {};
    v->modLevel = {};
    v->pitchOffset = 0.0;
    v->humanSemitones = humanSemitones;
    v->randomValue = hashedValue (int64_t (orderCounter), 0xA17Eu);
    const double glide = parameters.get (Extra::glide);
    const bool slides = glide > 0.002 && lastPitch >= 0.0 && (overlapping || ! mono);
    v->glideSeconds = slides ? glide : 0.0;
    v->glideFrom = slides ? lastPitch - note : 0.0;
    v->glideStart = 0.0;
    v->glideLands = false;
    lastPitch = note;
    for (auto& e : v->modEnvelope)
        e.start();
    const float rangeDb = 60.0f * parameters.dynamics.load();
    v->velocityGain = dbToGain (-rangeDb * (1.0f - float (velocity - 1) / 126.0f));
    v->fundamentalHz = tuning::frequencyHz (note, bendSemitones);
    resetEnvelopes (*v);
    v->envelope.start (patch.sample.attack > 0.0f ? double (patch.sample.attack) * attackScale() : parameters.attack.load() / 1000.0);
    designVoice (*v);
    if (const auto* studio = current->studio; studio != nullptr)
    {
        const auto model = chooseZones (*studio, note, velocity, turn % 2);
        const float gain = studio->gain * current->studioGain;
        v->studioReaders[0] = { model.low, 0.0, 1.0, model.low != nullptr ? gain * std::cos (float (M_PI_2) * model.highWeight) : 0.0f };
        v->studioReaders[1] = { model.high, 0.0, 1.0, model.high != nullptr ? gain * std::sin (float (M_PI_2) * model.highWeight) : 0.0f };
        if (model.low != nullptr)
            v->studioEnvelope.start (studio->attack > 0.0 ? studio->attack * attackScale() : parameters.attack.load() / 1000.0);
    }
    updatePitch (*v);
    readRoutes();
    modulateVoice (*v, 0, true);
}

/** One voice that sings from note to note: held notes slide without a new attack, separate ones strike the same voice again. */
bool Engine::slideTo (int note, int velocity, int channel, bool overlapping) noexcept
{
    const auto& patch = current->patch;
    if (patch.synth.legato <= 0.5f || patch.synth.gainDb <= silentDb)
        return false;
    Voice* singing = nullptr;
    for (auto& v : voices)
        if (v.synth.isActive() && ! v.synth.isCut() && (singing == nullptr || v.order > singing->order))
            singing = &v;
    if (singing == nullptr)
        return false;
    Voice& v = *singing;
    const bool recorded = (current->samples != nullptr && patch.sample.enabled > 0.5f) || current->studio != nullptr;
    const float others = std::max ({ patch.halo.gainDb, patch.glass.gainDb, patch.body.gainDb, patch.bell.gainDb, patch.air.gainDb, patch.pad.gainDb, patch.shimmer.gainDb, patch.fm.gainDb });
    const bool alone = ! recorded && others <= silentDb;
    const bool joined = overlapping && ! v.isReleasing() && ! v.heldByPedal;
    if (! joined && ! alone)
        return false;
    for (auto& other : voices)
        if (&other != &v && other.isActive() && ! other.isReleasing())
        {
            cutVoice (other, monoCutSeconds);
            other.keyReleased = true;
            other.heldByPedal = false;
        }
    const double slid = v.age - v.glideStart;
    const double left = slid < v.glideSeconds ? 1.0 - slid / v.glideSeconds : 0.0;
    const double glide = parameters.get (Extra::glide);
    v.glideFrom = v.note + v.glideFrom * (v.glideLands ? left * left : left) - note;
    if (usesChannels())
        v.glideFrom += (channelBend[size_t (v.channel)] - channelBend[size_t (channel)]) / 8192.0 * mpeBendSemitones;
    v.glideSeconds = joined && glide > 0.002 ? glide : 0.0;
    v.glideStart = v.age;
    v.glideLands = true;
    if (! joined)
    {
        const float rangeDb = 60.0f * parameters.dynamics.load();
        v.velocity = velocity;
        v.velocityGain = dbToGain (-rangeDb * (1.0f - float (velocity - 1) / 126.0f));
        v.synth.strikeAgain (v.velocityGain, float (velocity) / 127.0f);
        for (auto& e : v.modEnvelope)
            e.start();
    }
    v.note = note;
    v.channel = channel;
    v.pressure = 0.0f;
    v.order = ++orderCounter;
    v.keyReleased = false;
    v.heldByPedal = false;
    lastPitch = note;
    readRoutes();
    modulateVoice (v, 0, false);
    updatePitch (v);
    return true;
}

void Engine::noteOff (int note, int channel) noexcept
{
    const bool newest = heldCount > 0 && held[size_t (heldCount - 1)].note == note;
    forgetHeld (note, channel);
    if (parameters.get (Extra::voiceMode) > 0.5f && newest && heldCount > 0 && current != nullptr && ! switchingProgram)
    {
        const auto back = held[size_t (heldCount - 1)];
        startVoice (back.note, back.velocity, back.channel, true);
        return;
    }
    for (auto& v : voices)
    {
        if (! v.isActive() || v.note != note || v.keyReleased || (usesChannels() && v.channel != channel))
            continue;
        v.keyReleased = true;
        if (pedalDown)
            v.heldByPedal = true;
        else
            releaseVoice (v);
    }
}

void Engine::adoptControllers (const Engine& other) noexcept
{
    pedalDown = other.pedalDown;
    bendValue = other.bendValue;
    bendPending = true;
    wheel = other.wheel;
    channelPressure = other.channelPressure;
    channelSlide = other.channelSlide;
    channelBend = other.channelBend;
    heldCount = 0;
}

void Engine::sustainPedal (bool down) noexcept
{
    pedalDown = down;
    if (down)
        return;
    for (auto& v : voices)
    {
        if (v.isActive() && v.heldByPedal)
        {
            v.heldByPedal = false;
            releaseVoice (v);
        }
    }
}

void Engine::render (float* left, float* right, int start, int numSamples) noexcept
{
    float* l = left + start;
    float* r = right + start;
    for (auto& v : voices)
        if (v.isActive())
            renderVoice (v, l, r, numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        l[i] += residueLeft;
        r[i] += residueRight;
        residueLeft *= residueCoefficient;
        residueRight *= residueCoefficient;
    }

    if (current != nullptr)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            l[i] = highShelf[0].process (lowShelf[0].process (highpass[0].process (l[i])));
            r[i] = highShelf[1].process (lowShelf[1].process (highpass[1].process (r[i])));
        }
        if (current->patch.eq.presenceDb != 0.0f)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                l[i] = presence[0].process (l[i]);
                r[i] = presence[1].process (r[i]);
            }
        }
        if (ampOn)
            amp.process (l, r, numSamples);
        if (degradeOn)
            degrade.process (l, r, numSamples);
    }

    if (insertLeft != nullptr)
    {
        const float level = current != nullptr ? 1.0f / dbToGain (current->patch.master.gainDb) : 1.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            l[i] += level * insertLeft[start + i];
            r[i] += level * insertRight[start + i];
        }
    }

    if (! effectsBypassed && current != nullptr)
        effects.color (l, r, numSamples, effectSettings());

    const float targetCutoff = live (indexOf ("tone"), parameters.tone.load());
    const float targetToneMix = targetCutoff >= Parameters::toneRange.maximum - 1.0f ? 0.0f : 1.0f;
    smoothedCutoff = targetCutoff + (smoothedCutoff - targetCutoff) * std::pow (smoothingCoefficient, float (numSamples));
    if (toneMix > 0.0f || targetToneMix > 0.0f)
    {
        toneFilter[0].setup (smoothedCutoff, fs);
        toneFilter[1].setup (smoothedCutoff, fs);
        for (int i = 0; i < numSamples; ++i)
        {
            toneMix = targetToneMix > toneMix ? std::min (targetToneMix, toneMix + toneMixStep) : std::max (targetToneMix, toneMix - toneMixStep);
            l[i] += toneMix * (toneFilter[0].lowpass (l[i]) - l[i]);
            r[i] += toneMix * (toneFilter[1].lowpass (r[i]) - r[i]);
        }
    }

    if (! effectsBypassed && current != nullptr)
    {
        effects.motion (l, r, numSamples);
        followSpace (numSamples, false);
        const float drop = drownedDry * inMove[size_t (MoveKind::fullReverb)];
        std::array<std::array<float, internalBlock>, 2> dry;
        if (drop > 0.0f)
        {
            std::copy (l, l + numSamples, dry[0].begin());
            std::copy (r, r + numSamples, dry[1].begin());
        }
        reverb.process (l, r, numSamples);
        if (space != nullptr)
        {
            const float knob = parameters.space.load();
            convolver.process (l, r, numSamples, *space, spaceFade * washed (live (indexOf ("space"), knob >= 0.0f ? knob : current->patch.reverb.mix)));
        }
        if (drop > 0.0f || dryDrop > 0.0f)
        {
            const float step = (drop - dryDrop) / float (numSamples);
            for (int i = 0; i < numSamples && drop > 0.0f; ++i)
            {
                l[i] -= (dryDrop + step * float (i + 1)) * dry[0][size_t (i)];
                r[i] -= (dryDrop + step * float (i + 1)) * dry[1][size_t (i)];
            }
            dryDrop = drop;
        }
    }

    if (current != nullptr && current->patch.stereo.monoBelowHz > 0.0f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float mid = 0.5f * (l[i] + r[i]);
            const float side = sideHighpass.process (0.5f * (l[i] - r[i]));
            l[i] = mid + side;
            r[i] = mid - side;
        }
    }

    if (! effectsBypassed && current != nullptr)
    {
        halfTime.process (l, r, numSamples, parameters.get (Extra::halfTime), int (std::lround (parameters.get (Extra::halfTimeLength))), effects.beatNow(), effects.tempo(), rollingNow);
        effects.finish (l, r, numSamples);
        sink (l, r, numSamples);
        equalizer.process (l, r, numSamples, eqSettings ([this] (size_t offset) { return parameters.get (Extra::eq, int (offset)); }));
    }

    const float targetGain = wantedGain();
    for (int i = 0; i < numSamples; ++i)
    {
        smoothedGain = targetGain + (smoothedGain - targetGain) * smoothingCoefficient;
        l[i] = finiteOrZero (l[i] * smoothedGain);
        r[i] = finiteOrZero (r[i] * smoothedGain);
        if (! effectsBypassed)
            limiter.process (l[i], r[i]);
    }
}

void Engine::renderVoice (Voice& v, float* left, float* right, int numSamples) noexcept
{
    bool readersAlive = false;
    for (const auto& reader : v.readers)
        readersAlive = readersAlive || reader.zone != nullptr;
    if (v.envelope.isActive() && ! readersAlive && v.strike.size() == 0 && v.hammerLevel < 1.0e-6f)
        v.envelope.cut (0.0);
    if (v.fmEnvelope.isActive() && ! v.fm.isRinging() && v.clickLevel < 1.0e-6f)
        v.fmEnvelope.cut (0.0);
    const bool studioAlive = v.studioReaders[0].zone != nullptr || v.studioReaders[1].zone != nullptr;
    if (v.studioEnvelope.isActive() && ! studioAlive)
        v.studioEnvelope.cut (0.0);
    modulateVoice (v, numSamples, false);
    moveVoice (v, numSamples);
    const float perSample = 1.0f / float (numSamples);
    std::array<float, layerCount> layerStep {};
    for (size_t i = 0; i < layerStep.size(); ++i)
        layerStep[i] = (v.layerGoal[i] - v.layerGain[i]) * perSample;
    const float studioStep = (v.studioGoal - v.studioMix) * perSample;
    const float leftStep = (v.outLeftGoal - v.outLeft) * perSample;
    const float rightStep = (v.outRightGoal - v.outRight) * perSample;
    const auto readLayer = [this] (std::array<Reader, 2>& readers, float& sl, float& sr)
    {
        for (auto& reader : readers)
        {
            if (reader.zone == nullptr)
                continue;
            if (reader.position < 0.0)
            {
                reader.position += reader.increment;
                continue;
            }
            const auto& zone = *reader.zone;
            if (zone.loopEnd > 0 && reader.position >= double (zone.loopEnd))
                reader.position -= double (zone.loopEnd - zone.loopStart);
            const auto index = static_cast<int64_t> (reader.position);
            if (index >= zone.length() - 1)
            {
                reader.zone = nullptr;
                continue;
            }
            const float fraction = float (reader.position - double (index));
            const int64_t base = index + interpolationMargin;
            const double remaining = double (zone.length() - 1 - index) / reader.increment;
            const float endFade = zone.loopEnd > 0 ? 1.0f : float (std::min (1.0, remaining / (sampleEndFadeSeconds * fs)));
            const float g = reader.weight * zone.gain * zone.scale * endFade;
            if (zone.format == SampleFormat::int16)
            {
                const int16_t* data[2] = { zone.pcm16[0].data(), zone.pcm16[zone.channels > 1 ? 1 : 0].data() };
                readAny (interpolator, zone, data, base, fraction, reader.position, g, sl, sr);
            }
            else
            {
                const float* data[2] = { zone.pcm32[0].data(), zone.pcm32[zone.channels > 1 ? 1 : 0].data() };
                readAny (interpolator, zone, data, base, fraction, reader.position, g, sl, sr);
            }
            reader.position += reader.increment;
        }
    };
    const float studioSpread = current != nullptr && current->studio != nullptr ? std::clamp (float (v.note - 60) / 36.0f, -1.0f, 1.0f) * current->studio->spread : 0.0f;
    const float studioLeft = 1.0f - std::max (0.0f, studioSpread);
    const float studioRight = 1.0f + std::min (0.0f, studioSpread);
    const int filterMode = v.filterMode;
    const float formantMix = current != nullptr ? current->patch.pad.formant : 0.0f;
    const bool padFilterReady = v.padGain > 0.0f;
    const float subLevel = padFilterReady && current != nullptr ? current->patch.pad.sub : 0.0f;
    const bool synthOn = v.synth.isActive() && current != nullptr;
    std::array<float, internalBlock> synthLeft;
    std::array<float, internalBlock> synthRight;
    if (synthOn)
        v.synth.render (current->patch, synthLeft.data(), synthRight.data(), numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        float sl = 0.0f;
        float sr = 0.0f;
        const bool strikeActive = v.envelope.isActive();
        if (strikeActive)
            readLayer (v.readers, sl, sr);
        if (v.feltMix > 0.0f)
        {
            sl = v.feltLeft.lowpass (sl);
            sr = v.feltRight.lowpass (sr);
        }
        const bool monoSample = (v.readers[0].zone != nullptr && v.readers[0].zone->channels == 1)
                                || (v.readers[1].zone != nullptr && v.readers[1].zone->channels == 1);
        if (monoSample)
        {
            const float m = 0.5f * (sl + sr);
            sl = m * v.panLeft * float (M_SQRT2);
            sr = m * v.panRight * float (M_SQRT2);
        }

        float bl = 0.0f;
        float br = 0.0f;
        if (strikeActive)
            v.strike.render (bl, br);
        if (strikeActive && v.hammerLevel > 1.0e-6f)
        {
            const float h = v.hammerFilter.lowpass (v.noise.next()) * v.hammerLevel;
            v.hammerLevel *= v.hammerDecay;
            bl += h * v.panLeft;
            br += h * v.panRight;
        }

        for (size_t k = 0; k < layerStep.size(); ++k)
            v.layerGain[k] += layerStep[k];
        const float e = v.envelope.next() * v.velocityGain;
        float outL = e * (sl * v.layerGain[0] + bl * v.layerGain[2]);
        float outR = e * (sr * v.layerGain[0] + br * v.layerGain[2]);

        if (v.fmEnvelope.isActive())
        {
            float fl = 0.0f;
            float fr = 0.0f;
            v.fm.render (padWaves, fl, fr);
            if (v.clickLevel > 1.0e-6f)
            {
                const float tick = v.clickFilter.bandpass (v.noise.next()) * v.clickLevel;
                v.clickLevel *= v.clickDecay;
                fl += tick;
                fr += tick;
            }
            const float fe = v.fmEnvelope.next() * v.velocityGain * v.layerGain[6];
            outL += fe * fl;
            outR += fe * fr;
        }

        if (v.haloGain > 0.0f && v.haloEnvelope.isActive())
        {
            float hl = 0.0f;
            float hr = 0.0f;
            v.halo.render (hl, hr);
            const float he = v.haloEnvelope.next() * v.velocityGain * v.haloGain * v.layerGain[1];
            outL += he * hl;
            outR += he * hr;
        }

        if (v.airGain > 0.0f && v.airEnvelope.isActive())
        {
            const float nl = v.noise.next();
            const float nr = v.noise.next();
            const float ae = v.airEnvelope.next() * v.velocityGain * v.airGain * v.layerGain[3];
            outL += ae * (v.airFilters[0].bandpass (nl) + 0.6f * v.airFilters[2].bandpass (nl));
            outR += ae * (v.airFilters[1].bandpass (nr) + 0.6f * v.airFilters[3].bandpass (nr));
        }

        if (padFilterReady && v.padEnvelope.isActive())
        {
            float pl = 0.0f;
            float pr = 0.0f;
            for (auto& o : v.padOscillator)
            {
                const float warm = PadWaves::read (v.padWaves.warm, o.phase);
                const float s = warm + v.padMorph * (PadWaves::read (v.padWaves.glass, o.phase) - warm);
                o.phase += o.increment;
                pl += s * o.left;
                pr += s * o.right;
            }
            pl = v.padFilter[1].lowpass (v.padFilter[0].lowpass (pl));
            pr = v.padFilter[3].lowpass (v.padFilter[2].lowpass (pr));
            if (formantMix > 0.0f)
            {
                const float fl = 0.42f * v.formant[0].bandpass (pl) + 0.2f * v.formant[1].bandpass (pl) + 0.07f * v.formant[2].bandpass (pl);
                const float fr = 0.42f * v.formant[3].bandpass (pr) + 0.2f * v.formant[4].bandpass (pr) + 0.07f * v.formant[5].bandpass (pr);
                pl += formantMix * (fl - pl);
                pr += formantMix * (fr - pr);
            }
            const float subSample = subLevel * padWaves.sine (v.subPhase);
            v.subPhase += v.subIncrement;
            const float pe = smoothLevel (v.padEnvelope.next()) * v.velocityGain * v.padGain * v.layerGain[4];
            outL += pe * (pl + subSample);
            outR += pe * (pr + subSample);
        }

        if (v.shimmerGain > 0.0f && v.shimmerEnvelope.isActive())
        {
            float gl = 0.0f;
            float gr = 0.0f;
            for (auto& s : v.shimmer)
            {
                const float value = padWaves.sine (s.phase) * s.level;
                s.phase += s.increment;
                gl += value * s.left;
                gr += value * s.right;
            }
            const float se = smoothLevel (v.shimmerEnvelope.next()) * v.velocityGain * v.shimmerGain * v.layerGain[5];
            outL += se * gl;
            outR += se * gr;
        }

        if (synthOn)
        {
            outL += synthLeft[size_t (i)] * v.layerGain[7];
            outR += synthRight[size_t (i)] * v.layerGain[7];
        }

        if (v.studioEnvelope.isActive())
        {
            v.studioMix += studioStep;
            float ml = 0.0f;
            float mr = 0.0f;
            readLayer (v.studioReaders, ml, mr);
            const float level = smoothLevel (v.studioEnvelope.next()) * v.velocityGain * std::sin (float (M_PI_2) * v.studioMix);
            const float original = std::cos (float (M_PI_2) * v.studioMix);
            outL = original * outL + level * ml * studioLeft;
            outR = original * outR + level * mr * studioRight;
        }
        if (filterMode == 1)
        {
            outL = v.voiceFilter[2].lowpass (v.voiceFilter[0].lowpass (outL));
            outR = v.voiceFilter[3].lowpass (v.voiceFilter[1].lowpass (outR));
        }
        else if (filterMode == 2)
        {
            outL = 1.4f * v.voiceFilter[0].bandpass (outL);
            outR = 1.4f * v.voiceFilter[1].bandpass (outR);
        }
        else if (filterMode == 3)
        {
            outL = v.voiceFilter[2].highpass (v.voiceFilter[0].highpass (outL));
            outR = v.voiceFilter[3].highpass (v.voiceFilter[1].highpass (outR));
        }
        v.outLeft += leftStep;
        v.outRight += rightStep;
        outL *= v.outLeft;
        outR *= v.outRight;

        v.lastLeft = outL;
        v.lastRight = outR;
        left[i] += outL;
        right[i] += outR;
        if (! synthOn && ! v.isActive())
        {
            v.lastLeft = 0.0f;
            v.lastRight = 0.0f;
            break;
        }
    }
    if (synthOn && ! v.isActive())
    {
        v.lastLeft = 0.0f;
        v.lastRight = 0.0f;
    }
    v.layerGain = v.layerGoal;
    v.studioMix = v.studioGoal;
    v.outLeft = v.outLeftGoal;
    v.outRight = v.outRightGoal;
    v.strike.maintain (partialSilence);
    v.halo.maintain (partialSilence);
}
}
