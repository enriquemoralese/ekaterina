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
    juce::String partner;
    juce::String spaceFile;
    std::array<Drawing, 2> waves;
    float baseAttack = -1.0f;
    float baseRelease = -1.0f;
    Patch patch;
    std::vector<std::pair<juce::String, float>> parameters;
};

bool parsePreset (const juce::var& json, PresetData& preset, juce::String& error);

struct StudioInstrument
{
    const char* name;
    const char* folder;
};

inline constexpr std::array<StudioInstrument, 8> studioInstruments { { { "Tine", "studio_tine" }, { "Reed", "studio_reed" }, { "Pipe", "studio_pipe" },
                                                                       { "Strings", "studio_strings" }, { "Voices", "studio_voices" }, { "Choir", "studio_choir" },
                                                                       { "Orchestra", "studio_ensemble" }, { "Glass", "studio_glass" } } };

/** The recorded spaces that come with the instrument, in the order of the Reverb Type menu after Cloud. */
inline constexpr std::array<const char*, 5> shippedSpaces { "Plate", "Room", "Chapel", "Cathedral", "Garage" };
inline constexpr int noStudio = -1;
inline constexpr int studioFromPreset = -2;

struct LoadedProgram
{
    std::unique_ptr<Program> program;
    std::shared_ptr<const SampleSet> samples;
    std::shared_ptr<const SampleSet> studio;
    int studioSource = noStudio;
    juce::String partner;
    juce::String spaceFile;
    std::array<Drawing, 2> waves;
    std::vector<std::pair<juce::String, float>> parameters;
    juce::String recipe;
    juce::String error;
};

/** A drawn wave as saved in presets and projects. An empty drawing is written as nothing. */
juce::var drawingToVar (const Drawing&);
/** Reads one. False when it is damaged; nothing at all is an empty drawing. */
bool drawingFromVar (const juce::var&, Drawing&);

/** Builds a sound from the text of a preset. The result keeps that text, so a project can carry it. */
LoadedProgram loadRecipe (const juce::String& recipe, const juce::File& samplesFolder, SampleFormat format,
                          const std::function<bool()>& shouldCancel = {}, const juce::File& studioFolder = {}, int studioSource = noStudio);
LoadedProgram loadPreset (const juce::File& presetFile, const juce::File& samplesFolder, SampleFormat format,
                          const std::function<bool()>& shouldCancel = {}, const juce::File& studioFolder = {}, int studioSource = noStudio);

/** An impulse response at the wanted rate, reshaped to a decay time and levelled. Zero seconds keeps its own decay. */
std::unique_ptr<SpaceKernel> loadSpace (const juce::File& file, double sampleRate, double seconds);

juce::File installedDataFolder();
}
