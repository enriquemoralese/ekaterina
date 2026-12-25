#pragma once

#include "../Vocal.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

namespace ekaterina
{
/** A folder with a recording and a map.json that names it. Without cuts in the map the recording is cut when it loads. */
struct VocalInfo
{
    juce::String name;
    juce::String kind;
    juce::String description;
    juce::File folder;

    bool isSpoken() const { return kind == "Spoken"; }
};

inline constexpr double longestVoice = 300.0;

/** Reads a kit's map. The name is empty when the folder is not a kit. */
VocalInfo readVocalInfo (const juce::File& folder);

/** Mono audio of any file the system can decode, up to `longestVoice` seconds. Empty with an error when it cannot be used. */
std::vector<float> readVoice (const juce::File& file, double& rate, juce::String& error, const std::function<bool()>& shouldCancel = {});

std::unique_ptr<VocalKit> loadVocal (const juce::File& folder, juce::String& error, const std::function<bool()>& shouldCancel = {});

/** Copies a recording as a new kit folder. Leaves nothing behind when it fails or is cancelled. */
bool saveVocal (const juce::File& folder, const juce::String& name, const std::vector<float>& mono, double rate, juce::String& error, const std::function<bool()>& shouldCancel = {});
}
