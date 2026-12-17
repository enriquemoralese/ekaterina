#pragma once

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

    struct Equalizer
    {
        float highpassHz = 25.0f;
        float lowShelfHz = 180.0f;
        float lowShelfDb = 0.0f;
        float highShelfHz = 4500.0f;
        float highShelfDb = 0.0f;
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
    return {
        { "sample.enabled", 0.0f, 1.0f, &p.sample.enabled },
        { "sample.gainDb", -96.0f, 24.0f, &p.sample.gainDb },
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
        { "eq.highpassHz", 10.0f, 400.0f, &p.eq.highpassHz },
        { "eq.lowShelfHz", 40.0f, 1000.0f, &p.eq.lowShelfHz },
        { "eq.lowShelfDb", -24.0f, 24.0f, &p.eq.lowShelfDb },
        { "eq.highShelfHz", 1000.0f, 16000.0f, &p.eq.highShelfHz },
        { "eq.highShelfDb", -24.0f, 24.0f, &p.eq.highShelfDb },
        { "reverb.mix", 0.0f, 1.0f, &p.reverb.mix },
        { "reverb.decay", 0.2f, 20.0f, &p.reverb.decay },
        { "reverb.predelayMs", 0.0f, 200.0f, &p.reverb.predelayMs },
        { "reverb.dampingHz", 500.0f, 20000.0f, &p.reverb.dampingHz },
        { "reverb.size", 0.3f, 2.0f, &p.reverb.size },
        { "reverb.modulation", 0.0f, 1.0f, &p.reverb.modulation },
        { "reverb.lowCutHz", 20.0f, 1000.0f, &p.reverb.lowCutHz },
        { "stereo.spread", 0.0f, 1.0f, &p.stereo.spread },
    };
}
}
