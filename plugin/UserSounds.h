#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace usersounds
{
struct Pitch
{
    bool found = false;
    double hz = 0.0;
};

struct Imported
{
    juce::String name;
    juce::String error;
};

juce::File folder();
juce::File spacesFolder();
juce::String availableName (const juce::String& wanted);
Imported importSpace (const juce::File& source);
Pitch detectPitch (const std::vector<float>& mono, double sampleRate);
Imported import (const juce::File& source);
int rootNote (const juce::String& name);
bool setRootNote (const juce::String& name, int note);
}
