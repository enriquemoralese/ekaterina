#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <vector>

/** The values a knob stops at while it is turned, and the ones that carry a tick. Automation and saved values stay free. */
struct Steps
{
    std::vector<float> values;
    std::vector<float> marks;

    static Steps of (const juce::RangedAudioParameter&);
    /** Where a value sits, counted in steps. Between two steps it is a fraction. */
    static double placeOf (const Steps&, const juce::RangedAudioParameter&, float value);
};
