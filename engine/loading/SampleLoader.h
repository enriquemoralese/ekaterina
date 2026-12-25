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

/** A computed place of the author, the family it belongs to in the menu and the length it was made with. */
struct AuthorSpace
{
    const char* name;
    const char* family;
    float seconds;
};

/** In the order of the Reverb Place parameter, counted from 1. The order is frozen: songs store the number. */
inline constexpr std::array<AuthorSpace, 25> authorSpaces { {
    { "Velvet Booth", "Close", 0.4f }, { "Bedroom", "Close", 0.5f }, { "Wooden Attic", "Close", 0.9f }, { "Tiled Bath", "Close", 1.2f }, { "Stairwell", "Close", 2.1f },
    { "Music Room", "Halls", 1.4f }, { "Old Theatre", "Halls", 2.1f }, { "Ballroom", "Halls", 2.7f }, { "Monastery", "Halls", 3.9f }, { "Marble Palace", "Halls", 4.3f },
    { "Empty Warehouse", "Large and Dark", 3.2f }, { "Subway Tunnel", "Large and Dark", 3.6f }, { "Indoor Pool", "Large and Dark", 3.6f }, { "Deep Cave", "Large and Dark", 5.5f }, { "Next Door Club", "Large and Dark", 1.1f },
    { "Night Street", "Outside", 1.7f }, { "Rooftop", "Outside", 1.0f }, { "Pine Forest", "Outside", 1.7f }, { "Canyon", "Outside", 5.2f }, { "Snowfield", "Outside", 0.9f },
    { "Halo", "Dreams", 6.6f }, { "Slow Bloom", "Dreams", 5.7f }, { "Underwater", "Dreams", 4.4f }, { "Black Lake", "Dreams", 9.7f }, { "Northern Sky", "Dreams", 9.7f }
} };

/** The file of the chosen reverb inside the spaces folder. A place wins over a type; empty when neither is a recording. */
juce::String shippedSpaceFile (int type, int place);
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

/** An impulse response at the wanted rate, reshaped to a decay time and levelled. Zero seconds keeps its own decay.
    The places are as loud at every rate; the first types keep the level finished songs were made with, 3 dB more at twice the rate. */
std::unique_ptr<SpaceKernel> loadSpace (const juce::File& file, double sampleRate, double seconds, bool isPlace);

juce::File installedDataFolder();
}
