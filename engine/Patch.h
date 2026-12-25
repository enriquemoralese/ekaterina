#pragma once

#include <array>
#include <string>
#include <vector>

namespace ekaterina
{
inline constexpr float silentDb = -96.0f;

struct Patch
{
    struct SampleLayer
    {
        float enabled = 1.0f;
        float gainDb = 0.0f;
        float attack = 0.0f;
        float release = 0.0f;
        float aligned = 0.0f;
    } sample;

    struct Felt
    {
        float enabled = 0.0f;
        float softCutoff = 3.0f;
        float hardCutoff = 24.0f;
        float minimumHz = 350.0f;
    } felt;

    struct Body
    {
        float gainDb = silentDb;
        float brightness = 0.5f;
        float decay = 1.0f;
        float unisonCents = 0.7f;
        float aftersound = 0.35f;
        float hammer = 0.25f;
        float strikePosition = 0.125f;
    } body;

    struct Halo
    {
        float gainDb = silentDb;
        float attack = 0.6f;
        float sustain = 8.0f;
        float release = 3.0f;
        float detuneCents = 4.0f;
        float brightness = 0.4f;
        float width = 0.42f;
        float harmonics = 4.0f;
    } halo;

    struct Glass
    {
        float gainDb = silentDb;
        float ratio = 2.0f;
        float decay = 1.6f;
        float detuneCents = 1.5f;
    } glass;

    struct Air
    {
        float gainDb = silentDb;
        float attack = 0.08f;
        float decay = 3.0f;
        float q = 18.0f;
    } air;

    struct Bell
    {
        float gainDb = silentDb;
        float material = 0.0f;
        float brightness = 0.5f;
        float decay = 3.0f;
        float hum = 0.3f;
        float detuneCents = 2.0f;
        float beatHz = 0.8f;
        float driftCents = 0.0f;
        float tailRings = 1.0f;
    } bell;

    struct Pad
    {
        float gainDb = silentDb;
        float attack = 1.2f;
        float release = 3.0f;
        float shape = 0.0f;
        float cutoffHz = 1200.0f;
        float q = 0.6f;
        float detuneCents = 12.0f;
        float driftCents = 4.0f;
        float motion = 0.5f;
        float motionSeconds = 7.0f;
        float width = 0.8f;
        float sub = 0.2f;
        float wave = 0.0f;
        float octave = 0.0f;
        float formant = 0.0f;
        float vowel = 0.0f;
    } pad;

    struct Fm
    {
        float gainDb = silentDb;
        float attack = 0.001f;
        float release = 0.6f;
        float tailRings = 0.0f;
        float touch = 0.6f;
        float detuneCents = 4.0f;
        float width = 0.6f;
        float tremolo = 0.0f;
        float tremoloHz = 4.5f;
        float click = 0.0f;
    } fm;

    struct FmPair
    {
        float level = 0.0f;
        float ratio = 1.0f;
        float modRatio = 1.0f;
        float index = 0.0f;
        float indexDecay = 1.0f;
        float indexSustain = 0.0f;
        float decay = 4.0f;
    };
    FmPair fm1;
    FmPair fm2;
    FmPair fm3;

    struct Synth
    {
        float gainDb = silentDb;
        float unison = 1.0f;
        float unisonCents = 12.0f;
        float width = 0.6f;
        float driftCents = 3.0f;
        float freePhase = 1.0f;
        float pulseWidth = 0.5f;
        float pulseMotion = 0.0f;
        float pulseHz = 0.4f;
        float noise = 0.0f;
        float sub = 0.0f;
        float subOctave = 1.0f;
        float subShape = 0.0f;
        float legato = 0.0f;
        float vibratoCents = 0.0f;
        float vibratoHz = 5.2f;
        float vibratoDelay = 0.5f;
        float pitchEnv = 0.0f;
        float pitchTime = 0.08f;
        float formant = 0.0f;
        float vowel = 0.5f;
        float vowelEnv = 0.0f;
    } synth;

    struct Oscillator
    {
        float level = 0.0f;
        float wave = 2.0f;
        float semitones = 0.0f;
        float cents = 0.0f;
    };
    Oscillator osc1;
    Oscillator osc2;
    Oscillator osc3;

    struct Ladder
    {
        float cutoffHz = 1200.0f;
        float resonance = 0.1f;
        float drive = 0.1f;
        float keyTrack = 0.5f;
        float envOctaves = 0.0f;
        float touch = 0.5f;
        float motion = 0.1f;
        float motionSeconds = 5.0f;
    } ladder;

    struct Contour
    {
        float attack = 0.005f;
        float decay = 1.0f;
        float sustain = 1.0f;
        float release = 0.4f;
    };
    Contour filterEnv;
    Contour ampEnv;

    struct Master
    {
        float gainDb = 0.0f;
    } master;

    struct Shimmer
    {
        float gainDb = silentDb;
        float attack = 2.0f;
        float sustain = 0.0f;
        float release = 4.0f;
        float brightness = 0.5f;
        float motion = 0.8f;
        float motionSeconds = 6.0f;
        float width = 0.9f;
    } shimmer;

    struct Degrade
    {
        float rateHz = 0.0f;
        float smooth = 1.0f;
        float bits = 0.0f;
        float dither = 1.0f;
        float driveDb = 0.0f;
        float noise = 0.0f;
        float levelDb = 0.0f;
        float makeupDb = 0.0f;
    } degrade;

    struct Amp
    {
        float on = 0.0f;
        float preDb = 6.0f;
        float lowDb = 0.0f;
        float midDb = 0.0f;
        float highDb = 0.0f;
        float driveDb = 6.0f;
        float sag = 0.3f;
        float cabinet = 1.0f;
        float postLowDb = 0.0f;
        float postHighDb = 0.0f;
        float levelDb = 0.0f;
        float makeupDb = 0.0f;
    } amp;

    struct Equalizer
    {
        float highpassHz = 25.0f;
        float lowShelfHz = 180.0f;
        float lowShelfDb = 0.0f;
        float highShelfHz = 4500.0f;
        float highShelfDb = 0.0f;
        float presenceHz = 3500.0f;
        float presenceDb = 0.0f;
        float presenceQ = 0.7f;
    } eq;

    struct ReverbSettings
    {
        float mix = 0.0f;
        float decay = 3.5f;
        float predelayMs = 20.0f;
        float dampingHz = 5000.0f;
        float size = 1.0f;
        float modulation = 0.5f;
        float lowCutHz = 180.0f;
    } reverb;

    struct Stereo
    {
        float spread = 0.0f;
        float monoBelowHz = 0.0f;
    } stereo;
};

struct PatchField
{
    const char* key;
    float minimum;
    float maximum;
    float* target;
};

inline std::vector<PatchField> patchFields (Patch& p)
{
    std::vector<PatchField> fields {
        { "sample.enabled", 0.0f, 1.0f, &p.sample.enabled },
        { "sample.gainDb", -96.0f, 24.0f, &p.sample.gainDb },
        { "sample.attack", 0.0f, 10.0f, &p.sample.attack },
        { "sample.release", 0.0f, 20.0f, &p.sample.release },
        { "sample.aligned", 0.0f, 1.0f, &p.sample.aligned },
        { "felt.enabled", 0.0f, 1.0f, &p.felt.enabled },
        { "felt.softCutoff", 1.0f, 64.0f, &p.felt.softCutoff },
        { "felt.hardCutoff", 1.0f, 200.0f, &p.felt.hardCutoff },
        { "felt.minimumHz", 50.0f, 5000.0f, &p.felt.minimumHz },
        { "body.gainDb", -96.0f, 24.0f, &p.body.gainDb },
        { "body.brightness", 0.0f, 1.0f, &p.body.brightness },
        { "body.decay", 0.1f, 4.0f, &p.body.decay },
        { "body.unisonCents", 0.0f, 10.0f, &p.body.unisonCents },
        { "body.aftersound", 0.0f, 1.0f, &p.body.aftersound },
        { "body.hammer", 0.0f, 1.0f, &p.body.hammer },
        { "body.strikePosition", 0.05f, 0.5f, &p.body.strikePosition },
        { "halo.gainDb", -96.0f, 24.0f, &p.halo.gainDb },
        { "halo.attack", 0.001f, 5.0f, &p.halo.attack },
        { "halo.sustain", 0.5f, 60.0f, &p.halo.sustain },
        { "halo.release", 0.05f, 12.0f, &p.halo.release },
        { "halo.detuneCents", 0.0f, 30.0f, &p.halo.detuneCents },
        { "halo.brightness", 0.0f, 1.0f, &p.halo.brightness },
        { "halo.width", 0.0f, 1.0f, &p.halo.width },
        { "halo.harmonics", 1.0f, 8.0f, &p.halo.harmonics },
        { "glass.gainDb", -96.0f, 24.0f, &p.glass.gainDb },
        { "glass.ratio", 1.0f, 8.0f, &p.glass.ratio },
        { "glass.decay", 0.05f, 10.0f, &p.glass.decay },
        { "glass.detuneCents", 0.0f, 20.0f, &p.glass.detuneCents },
        { "air.gainDb", -96.0f, 24.0f, &p.air.gainDb },
        { "air.attack", 0.001f, 3.0f, &p.air.attack },
        { "air.decay", 0.1f, 20.0f, &p.air.decay },
        { "air.q", 1.0f, 100.0f, &p.air.q },
        { "bell.gainDb", -96.0f, 24.0f, &p.bell.gainDb },
        { "bell.material", 0.0f, 1.0f, &p.bell.material },
        { "bell.brightness", 0.0f, 1.0f, &p.bell.brightness },
        { "bell.decay", 0.1f, 20.0f, &p.bell.decay },
        { "bell.hum", 0.0f, 1.0f, &p.bell.hum },
        { "bell.detuneCents", 0.0f, 40.0f, &p.bell.detuneCents },
        { "bell.beatHz", 0.0f, 8.0f, &p.bell.beatHz },
        { "bell.driftCents", 0.0f, 30.0f, &p.bell.driftCents },
        { "bell.tailRings", 0.0f, 1.0f, &p.bell.tailRings },
        { "pad.gainDb", -96.0f, 24.0f, &p.pad.gainDb },
        { "pad.attack", 0.001f, 10.0f, &p.pad.attack },
        { "pad.release", 0.05f, 20.0f, &p.pad.release },
        { "pad.shape", 0.0f, 1.0f, &p.pad.shape },
        { "pad.cutoffHz", 100.0f, 16000.0f, &p.pad.cutoffHz },
        { "pad.q", 0.3f, 4.0f, &p.pad.q },
        { "pad.detuneCents", 0.0f, 50.0f, &p.pad.detuneCents },
        { "pad.driftCents", 0.0f, 30.0f, &p.pad.driftCents },
        { "pad.motion", 0.0f, 1.0f, &p.pad.motion },
        { "pad.motionSeconds", 0.5f, 60.0f, &p.pad.motionSeconds },
        { "pad.width", 0.0f, 1.0f, &p.pad.width },
        { "pad.sub", 0.0f, 1.0f, &p.pad.sub },
        { "pad.wave", 0.0f, 1.0f, &p.pad.wave },
        { "pad.octave", 0.0f, 1.0f, &p.pad.octave },
        { "pad.formant", 0.0f, 1.0f, &p.pad.formant },
        { "pad.vowel", 0.0f, 1.0f, &p.pad.vowel },
        { "fm.gainDb", -96.0f, 24.0f, &p.fm.gainDb },
        { "fm.attack", 0.0005f, 5.0f, &p.fm.attack },
        { "fm.release", 0.02f, 20.0f, &p.fm.release },
        { "fm.tailRings", 0.0f, 1.0f, &p.fm.tailRings },
        { "fm.touch", 0.0f, 1.0f, &p.fm.touch },
        { "fm.detuneCents", 0.0f, 40.0f, &p.fm.detuneCents },
        { "fm.width", 0.0f, 1.0f, &p.fm.width },
        { "fm.tremolo", 0.0f, 1.0f, &p.fm.tremolo },
        { "fm.tremoloHz", 0.1f, 12.0f, &p.fm.tremoloHz },
        { "fm.click", 0.0f, 1.0f, &p.fm.click },
        { "synth.gainDb", -96.0f, 24.0f, &p.synth.gainDb },
        { "synth.unison", 1.0f, 5.0f, &p.synth.unison },
        { "synth.unisonCents", 0.0f, 60.0f, &p.synth.unisonCents },
        { "synth.width", 0.0f, 1.0f, &p.synth.width },
        { "synth.driftCents", 0.0f, 20.0f, &p.synth.driftCents },
        { "synth.freePhase", 0.0f, 1.0f, &p.synth.freePhase },
        { "synth.pulseWidth", 0.05f, 0.95f, &p.synth.pulseWidth },
        { "synth.pulseMotion", 0.0f, 1.0f, &p.synth.pulseMotion },
        { "synth.pulseHz", 0.02f, 8.0f, &p.synth.pulseHz },
        { "synth.noise", 0.0f, 1.0f, &p.synth.noise },
        { "synth.sub", 0.0f, 2.0f, &p.synth.sub },
        { "synth.subOctave", 0.0f, 2.0f, &p.synth.subOctave },
        { "synth.subShape", 0.0f, 1.0f, &p.synth.subShape },
        { "synth.legato", 0.0f, 1.0f, &p.synth.legato },
        { "synth.vibratoCents", 0.0f, 60.0f, &p.synth.vibratoCents },
        { "synth.vibratoHz", 0.1f, 9.0f, &p.synth.vibratoHz },
        { "synth.vibratoDelay", 0.0f, 5.0f, &p.synth.vibratoDelay },
        { "synth.pitchEnv", -24.0f, 24.0f, &p.synth.pitchEnv },
        { "synth.pitchTime", 0.005f, 2.0f, &p.synth.pitchTime },
        { "synth.formant", 0.0f, 1.0f, &p.synth.formant },
        { "synth.vowel", 0.0f, 1.0f, &p.synth.vowel },
        { "synth.vowelEnv", -1.0f, 1.0f, &p.synth.vowelEnv },
        { "ladder.cutoffHz", 20.0f, 20000.0f, &p.ladder.cutoffHz },
        { "ladder.resonance", 0.0f, 1.0f, &p.ladder.resonance },
        { "ladder.drive", 0.0f, 1.0f, &p.ladder.drive },
        { "ladder.keyTrack", 0.0f, 1.0f, &p.ladder.keyTrack },
        { "ladder.envOctaves", -6.0f, 8.0f, &p.ladder.envOctaves },
        { "ladder.touch", 0.0f, 3.0f, &p.ladder.touch },
        { "ladder.motion", 0.0f, 2.0f, &p.ladder.motion },
        { "ladder.motionSeconds", 0.5f, 60.0f, &p.ladder.motionSeconds },
        { "master.gainDb", -24.0f, 24.0f, &p.master.gainDb },
        { "shimmer.gainDb", -96.0f, 24.0f, &p.shimmer.gainDb },
        { "shimmer.attack", 0.001f, 10.0f, &p.shimmer.attack },
        { "shimmer.sustain", 0.0f, 60.0f, &p.shimmer.sustain },
        { "shimmer.release", 0.05f, 20.0f, &p.shimmer.release },
        { "shimmer.brightness", 0.0f, 1.0f, &p.shimmer.brightness },
        { "shimmer.motion", 0.0f, 1.0f, &p.shimmer.motion },
        { "shimmer.motionSeconds", 0.5f, 60.0f, &p.shimmer.motionSeconds },
        { "shimmer.width", 0.0f, 1.0f, &p.shimmer.width },
        { "degrade.rateHz", 0.0f, 48000.0f, &p.degrade.rateHz },
        { "degrade.smooth", 0.0f, 1.0f, &p.degrade.smooth },
        { "degrade.bits", 0.0f, 24.0f, &p.degrade.bits },
        { "degrade.dither", 0.0f, 1.0f, &p.degrade.dither },
        { "degrade.driveDb", 0.0f, 36.0f, &p.degrade.driveDb },
        { "degrade.noise", 0.0f, 1.0f, &p.degrade.noise },
        { "degrade.levelDb", -24.0f, 24.0f, &p.degrade.levelDb },
        { "amp.on", 0.0f, 1.0f, &p.amp.on },
        { "amp.preDb", -12.0f, 36.0f, &p.amp.preDb },
        { "amp.lowDb", -12.0f, 12.0f, &p.amp.lowDb },
        { "amp.midDb", -12.0f, 12.0f, &p.amp.midDb },
        { "amp.highDb", -12.0f, 12.0f, &p.amp.highDb },
        { "amp.driveDb", 0.0f, 36.0f, &p.amp.driveDb },
        { "amp.sag", 0.0f, 1.0f, &p.amp.sag },
        { "amp.cabinet", 0.0f, 1.0f, &p.amp.cabinet },
        { "amp.postLowDb", -12.0f, 12.0f, &p.amp.postLowDb },
        { "amp.postHighDb", -12.0f, 12.0f, &p.amp.postHighDb },
        { "amp.levelDb", -24.0f, 24.0f, &p.amp.levelDb },
        { "eq.highpassHz", 10.0f, 400.0f, &p.eq.highpassHz },
        { "eq.lowShelfHz", 40.0f, 1000.0f, &p.eq.lowShelfHz },
        { "eq.lowShelfDb", -24.0f, 24.0f, &p.eq.lowShelfDb },
        { "eq.highShelfHz", 1000.0f, 16000.0f, &p.eq.highShelfHz },
        { "eq.highShelfDb", -24.0f, 24.0f, &p.eq.highShelfDb },
        { "eq.presenceHz", 1000.0f, 8000.0f, &p.eq.presenceHz },
        { "eq.presenceDb", -24.0f, 12.0f, &p.eq.presenceDb },
        { "eq.presenceQ", 0.2f, 4.0f, &p.eq.presenceQ },
        { "reverb.mix", 0.0f, 1.0f, &p.reverb.mix },
        { "reverb.decay", 0.2f, 20.0f, &p.reverb.decay },
        { "reverb.predelayMs", 0.0f, 200.0f, &p.reverb.predelayMs },
        { "reverb.dampingHz", 500.0f, 20000.0f, &p.reverb.dampingHz },
        { "reverb.size", 0.3f, 2.0f, &p.reverb.size },
        { "reverb.modulation", 0.0f, 1.0f, &p.reverb.modulation },
        { "reverb.lowCutHz", 20.0f, 1000.0f, &p.reverb.lowCutHz },
        { "stereo.spread", 0.0f, 1.0f, &p.stereo.spread },
        { "stereo.monoBelowHz", 0.0f, 400.0f, &p.stereo.monoBelowHz },
    };
    const auto addPair = [&fields] (const std::array<const char*, 7>& keys, Patch::FmPair& pair)
    {
        fields.push_back ({ keys[0], 0.0f, 1.0f, &pair.level });
        fields.push_back ({ keys[1], 0.1f, 20.0f, &pair.ratio });
        fields.push_back ({ keys[2], 0.1f, 20.0f, &pair.modRatio });
        fields.push_back ({ keys[3], 0.0f, 12.0f, &pair.index });
        fields.push_back ({ keys[4], 0.005f, 30.0f, &pair.indexDecay });
        fields.push_back ({ keys[5], 0.0f, 1.0f, &pair.indexSustain });
        fields.push_back ({ keys[6], 0.0f, 40.0f, &pair.decay });
    };
    addPair ({ "fm1.level", "fm1.ratio", "fm1.modRatio", "fm1.index", "fm1.indexDecay", "fm1.indexSustain", "fm1.decay" }, p.fm1);
    addPair ({ "fm2.level", "fm2.ratio", "fm2.modRatio", "fm2.index", "fm2.indexDecay", "fm2.indexSustain", "fm2.decay" }, p.fm2);
    addPair ({ "fm3.level", "fm3.ratio", "fm3.modRatio", "fm3.index", "fm3.indexDecay", "fm3.indexSustain", "fm3.decay" }, p.fm3);
    const auto addOscillator = [&fields] (const std::array<const char*, 4>& keys, Patch::Oscillator& o)
    {
        fields.push_back ({ keys[0], 0.0f, 1.0f, &o.level });
        fields.push_back ({ keys[1], 0.0f, 3.0f, &o.wave });
        fields.push_back ({ keys[2], -36.0f, 36.0f, &o.semitones });
        fields.push_back ({ keys[3], -50.0f, 50.0f, &o.cents });
    };
    addOscillator ({ "osc1.level", "osc1.wave", "osc1.semitones", "osc1.cents" }, p.osc1);
    addOscillator ({ "osc2.level", "osc2.wave", "osc2.semitones", "osc2.cents" }, p.osc2);
    addOscillator ({ "osc3.level", "osc3.wave", "osc3.semitones", "osc3.cents" }, p.osc3);
    const auto addContour = [&fields] (const std::array<const char*, 4>& keys, Patch::Contour& c)
    {
        fields.push_back ({ keys[0], 0.0005f, 10.0f, &c.attack });
        fields.push_back ({ keys[1], 0.005f, 30.0f, &c.decay });
        fields.push_back ({ keys[2], 0.0f, 1.0f, &c.sustain });
        fields.push_back ({ keys[3], 0.005f, 20.0f, &c.release });
    };
    addContour ({ "filterEnv.attack", "filterEnv.decay", "filterEnv.sustain", "filterEnv.release" }, p.filterEnv);
    addContour ({ "ampEnv.attack", "ampEnv.decay", "ampEnv.sustain", "ampEnv.release" }, p.ampEnv);
    return fields;
}
}
