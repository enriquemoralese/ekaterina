#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace ekaterina
{
namespace
{
constexpr auto targetParameters = []
{
    std::array<size_t, modulationTargets.size()> list {};
    for (size_t i = 0; i < list.size(); ++i)
        list[i] = i < firstKnobTarget ? parameterDescriptions.size() : indexOf (modulationTargets[i].id);
    return list;
}();

constexpr size_t targetOf (std::string_view id)
{
    for (size_t i = firstKnobTarget; i < modulationTargets.size(); ++i)
        if (id == modulationTargets[i].id)
            return i;
    return 0;
}

constexpr size_t targetFilter = targetOf ("filterCutoff");
constexpr size_t targetReso = targetOf ("filterReso");
constexpr auto targetLayers = []
{
    std::array<size_t, layerCount> list {};
    for (size_t i = 0; i < list.size(); ++i)
        list[i] = targetOf (parameterDescriptions[indexOf (layerKnobs[i])].id);
    return list;
}();
constexpr size_t targetStudio = targetOf ("studio");
static_assert (targetFilter > 0 && targetReso > 0 && targetLayers.front() > 0 && targetLayers.back() > 0 && targetStudio > 0);

constexpr int lfoStride = int (Extra::lfo2Shape) - int (Extra::lfo1Shape);
constexpr int envelopeStride = int (Extra::env2Attack) - int (Extra::env1Attack);
constexpr double spaceFadeSeconds = 0.012;
constexpr double drawnEdgeSeconds = 0.005;

uint32_t sharedSeed (int lfo) noexcept { return 0x51EDu + uint32_t (lfo); }
uint32_t voiceSeed (uint64_t order) noexcept { return uint32_t (order) * 7919u; }

double cyclesPerSecond (const Parameters& p, int lfo, double tempo) noexcept
{
    const int shift = lfo * lfoStride;
    if (p.get (Extra::lfo1Sync, shift) > 0.5f)
        return tempo / 60.0 / lfoBeats[size_t (std::clamp (int (std::lround (p.get (Extra::lfo1Beats, shift))), 0, int (lfoBeats.size()) - 1))];
    return p.get (Extra::lfo1Rate, shift);
}
}

void Engine::setTransport (double bpm, double beat, bool rolling) noexcept
{
    effects.setTransport (bpm, beat, rolling);
    tempo = std::clamp (std::isfinite (bpm) ? bpm : 140.0, 40.0, 300.0);
    rollingNow = rolling && std::isfinite (beat);
    if (rollingNow)
        songBeat = beat;
}

void Engine::readRoutes() noexcept
{
    activeRoutes = 0;
    for (int i = 0; i < routeCount; ++i)
    {
        const int source = int (std::lround (parameters.get (Extra::routes, 3 * i)));
        const int target = int (std::lround (parameters.get (Extra::routes, 3 * i + 1)));
        const float amount = parameters.get (Extra::routes, 3 * i + 2);
        if (source <= 0 || source >= int (Source::count) || target <= 0 || target >= int (modulationTargets.size()) || amount == 0.0f)
            continue;
        routes[size_t (activeRoutes++)] = { Source (source), size_t (target), amount };
    }
}

float Engine::sourceValue (Source source, const Voice& v) const noexcept
{
    const auto lfo = [this, &v] (int i)
    {
        const int shift = i * lfoStride;
        const int shape = int (std::lround (parameters.get (Extra::lfo1Shape, shift)));
        const float fade = parameters.get (Extra::lfo1Fade, shift);
        const float arrived = fade > 0.0f ? float (std::min (1.0, v.age / fade)) : 1.0f;
        const bool own = parameters.get (Extra::lfo1Trigger, shift) > 0.5f;
        const double cycles = own ? v.lfoCycles[size_t (i)] : lfoCycles[size_t (i)];
        if (waves[size_t (i)].replaces (shape))
            return arrived * waves[size_t (i)].read (cycles, drawnEdgeSeconds * cyclesPerSecond (parameters, i, tempo));
        return arrived * lfoValue (shape, cycles, own ? voiceSeed (v.order) : sharedSeed (i));
    };
    const auto channel = size_t (usesChannels() ? v.channel : 0);
    const auto pressure = [&] { return std::max ({ v.pressure, channelPressure[0], channelPressure[channel] }); };
    switch (source)
    {
        case Source::lfo1: return lfo (0);
        case Source::lfo2: return lfo (1);
        case Source::env1: return v.modLevel[0];
        case Source::env2: return v.modLevel[1];
        case Source::velocity: return float (v.velocity) / 127.0f;
        case Source::wheel: return wheel;
        case Source::pressure: return pressure();
        case Source::slide: return std::max (channelSlide[0], channelSlide[channel]);
        case Source::note: return std::clamp (float (v.note - 60) / 36.0f, -1.0f, 1.0f);
        case Source::random: return v.randomValue;
        case Source::macro1: return parameters.get (Extra::macro1);
        case Source::macro2: return parameters.get (Extra::macro2);
        case Source::macro3: return parameters.get (Extra::macro3);
        case Source::macro4: return parameters.get (Extra::macro4);
        case Source::lfo1ByWheel: return wheel > 0.0f ? wheel * lfo (0) : 0.0f;
        case Source::lfo1ByPressure: return pressure() > 0.0f ? pressure() * lfo (0) : 0.0f;
        case Source::vibratoByWheel: return wheel > 0.0f ? wheel * lfoValue (0, vibratoCycles, 0) : 0.0f;
        case Source::vibratoByPressure: return pressure() > 0.0f ? pressure() * lfoValue (0, vibratoCycles, 0) : 0.0f;
        case Source::none:
        case Source::count: break;
    }
    return 0.0f;
}

void Engine::modulateVoice (Voice& v, int numSamples, bool snap) noexcept
{
    const double seconds = double (numSamples) / fs;
    v.age += seconds;
    for (int i = 0; i < 2; ++i)
    {
        const int shift = i * envelopeStride;
        v.lfoCycles[size_t (i)] += seconds * cyclesPerSecond (parameters, i, tempo);
        v.modLevel[size_t (i)] = v.modEnvelope[size_t (i)].advance (seconds, parameters.get (Extra::env1Attack, shift), parameters.get (Extra::env1Decay, shift),
                                                                   parameters.get (Extra::env1Sustain, shift), parameters.get (Extra::env1Release, shift));
    }
    v.offset.fill (0.0f);
    for (int i = 0; i < activeRoutes; ++i)
        v.offset[routes[size_t (i)].target] += routes[size_t (i)].amount * sourceValue (routes[size_t (i)].source, v);

    double semitones = 12.0 * double (v.offset[targetPitch]) + v.humanSemitones;
    if (const double slid = v.age - v.glideStart; slid < v.glideSeconds)
    {
        const double left = 1.0 - slid / v.glideSeconds;
        semitones += v.glideFrom * (v.glideLands ? left * left : left);
    }
    if (usesChannels() && v.channel > 0)
        semitones += (channelBend[size_t (v.channel)] - 8192) / 8192.0 * mpeBendSemitones;
    if (std::abs (semitones - v.pitchOffset) > 1.0e-4 || (semitones == 0.0 && v.pitchOffset != 0.0))
    {
        v.pitchOffset = semitones;
        updatePitch (v);
    }
    v.fm.setDepth (std::exp2 (3.0f * v.offset[targetFmDepth]));

    for (size_t i = 0; i < layerCount; ++i)
    {
        const float db = moved (parameterDescriptions[indexOf (layerKnobs[i])], parameters.get (layerKnobs[i]), v.offset[targetLayers[i]]);
        if (db != v.layerDb[i] || snap)
        {
            v.layerDb[i] = db;
            v.layerGoal[i] = db <= layerOffDb ? 0.0f : std::pow (10.0f, db / 20.0f);
        }
    }
    v.studioGoal = moved (parameterDescriptions[indexOf (Extra::studio)], parameters.get (Extra::studio), v.offset[targetStudio]);

    const float level = std::max (0.0f, 1.0f + v.offset[targetLevel]);
    const float pan = std::clamp (v.offset[targetPan], -1.0f, 1.0f);
    v.outLeftGoal = level * (1.0f - std::max (0.0f, pan));
    v.outRightGoal = level * (1.0f + std::min (0.0f, pan));

    const int mode = int (std::lround (parameters.get (Extra::filterMode)));
    if (mode > 0)
    {
        const float cutoff = moved (parameterDescriptions[indexOf (Extra::filterCutoff)], parameters.get (Extra::filterCutoff), v.offset[targetFilter]);
        const float reso = moved (parameterDescriptions[indexOf (Extra::filterReso)], parameters.get (Extra::filterReso), v.offset[targetReso]);
        const bool fresh = snap || v.filterMode == 0;
        if (fresh)
            for (auto& f : v.voiceFilter)
                f.reset();
        const double follow = fresh ? 1.0 : 1.0 - std::exp (-seconds / 0.004);
        v.cutoffHz = fresh ? double (cutoff) : v.cutoffHz * std::pow (double (cutoff) / v.cutoffHz, follow);
        v.voiceFilter[0].setup (v.cutoffHz, fs, 0.6 * std::pow (18.0, double (reso)));
        v.voiceFilter[1].copyCoefficients (v.voiceFilter[0]);
        v.voiceFilter[2].setup (v.cutoffHz, fs, 0.6);
        v.voiceFilter[3].copyCoefficients (v.voiceFilter[2]);
    }
    v.filterMode = mode;

    if (snap)
    {
        v.layerGain = v.layerGoal;
        v.studioMix = v.studioGoal;
        v.outLeft = v.outLeftGoal;
        v.outRight = v.outRightGoal;
    }
}

void Engine::modulateMaster (int numSamples) noexcept
{
    readRoutes();
    const double seconds = double (numSamples) / fs;
    for (int i = 0; i < 2; ++i)
    {
        const int shift = i * lfoStride;
        const double rate = cyclesPerSecond (parameters, i, tempo);
        if (parameters.get (Extra::lfo1Sync, shift) > 0.5f && rollingNow)
            lfoCycles[size_t (i)] = songBeat * rate * 60.0 / tempo;
        else
            lfoCycles[size_t (i)] += seconds * rate;
    }
    songBeat += seconds * tempo / 60.0;
    vibratoCycles += seconds * vibratoHz;

    const Voice* focus = nullptr;
    for (const auto& v : voices)
        if (v.isActive() && (focus == nullptr || v.order > focus->order))
            focus = &v;
    if (focus != nullptr)
        for (int i = 1; i < int (Source::count); ++i)
            lastSources[size_t (i)] = sourceValue (Source (i), *focus);
    else
    {
        Voice& rest = restVoice;
        rest.age = 1.0e6;
        for (int i = 0; i < 2; ++i)
            rest.lfoCycles[size_t (i)] = lfoCycles[size_t (i)];
        for (const auto s : { Source::lfo1, Source::lfo2, Source::wheel, Source::pressure, Source::slide, Source::macro1, Source::macro2, Source::macro3, Source::macro4,
                              Source::lfo1ByWheel, Source::lfo1ByPressure, Source::vibratoByWheel, Source::vibratoByPressure })
            lastSources[size_t (s)] = sourceValue (s, rest);
        lastSources[size_t (Source::env1)] = 0.0f;
        lastSources[size_t (Source::env2)] = 0.0f;
    }

    for (int i = 0; i < 2; ++i)
    {
        const bool own = focus != nullptr && parameters.get (Extra::lfo1Trigger, i * lfoStride) > 0.5f;
        lfoShown[size_t (i)].store (own ? focus->lfoCycles[size_t (i)] : lfoCycles[size_t (i)], std::memory_order_relaxed);
        seedShown[size_t (i)].store (own ? voiceSeed (focus->order) : sharedSeed (i), std::memory_order_relaxed);
    }

    globalOffset.fill (0.0f);
    for (int i = 0; i < activeRoutes; ++i)
    {
        const auto& route = routes[size_t (i)];
        if (const auto parameter = targetParameters[route.target]; parameter < globalOffset.size())
            globalOffset[parameter] += route.amount * lastSources[size_t (route.source)];
    }
    for (const auto parameter : targetParameters)
        if (parameter < shown.size())
            shown[parameter].store (globalOffset[parameter], std::memory_order_relaxed);
    for (size_t i = 0; i < lastSources.size(); ++i)
        shownSources[i].store (lastSources[i], std::memory_order_relaxed);
}

void Engine::adoptSpace (int numSamples) noexcept
{
    const auto* wanted = pendingSpace.load (std::memory_order_acquire);
    const float step = float (double (numSamples) / (spaceFadeSeconds * fs));
    if (wanted == space)
    {
        spaceFade = space != nullptr ? std::min (1.0f, spaceFade + step) : 0.0f;
        return;
    }
    spaceFade = std::max (0.0f, spaceFade - step);
    if (spaceFade > 0.0f && space != nullptr && ! idle)
        return;
    if (wanted == nullptr)
        convolver.reset();
    space = wanted;
    spaceFade = 0.0f;
    spaceHeld.store (space, std::memory_order_release);
}
}
