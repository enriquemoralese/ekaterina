#pragma once

#include "../Engine.h"
#include "../Samples.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace ekaterina
{
struct SampleLoadResult
{
    std::shared_ptr<const SampleSet> samples;
    juce::String error;
};

SampleLoadResult loadSampleMap (const juce::File& map, SampleFormat format, const std::function<bool()>& shouldCancel = {});
SampleLoadResult acquireSharedSamples (const juce::File& map, SampleFormat format, const std::function<bool()>& shouldCancel = {});
int decodedSampleSets();

struct PresetData
{
    juce::String name;
    juce::String samplesPath;
    Patch patch;
    std::vector<std::pair<juce::String, float>> parameters;
};

bool parsePreset (const juce::var& json, PresetData& preset, juce::String& error);

struct LoadedProgram
{
    std::unique_ptr<Program> program;
    std::shared_ptr<const SampleSet> samples;
    std::vector<std::pair<juce::String, float>> parameters;
    juce::String error;
};

LoadedProgram loadPreset (const juce::File& presetFile, const juce::File& samplesFolder, SampleFormat format,
                          const std::function<bool()>& shouldCancel = {});

juce::File installedDataFolder();
}
