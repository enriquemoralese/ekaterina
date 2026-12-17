#pragma once

#include "Processor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

class Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;

    Processor& owner;
    juce::LookAndFeel_V4 style;
    std::array<Knob, ekaterina::parameterDescriptions.size()> knobs;
    juce::Label status;
    juce::MidiKeyboardComponent keyboard;
    juce::String shownPreset;
};
