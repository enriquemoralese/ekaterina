#include "Editor.h"

namespace
{
const juce::Colour background { 0xff111315 };
const juce::Colour textColour { 0xffd9dcdf };
const juce::Colour dim { 0xff7d838a };
const juce::Colour accent { 0xffb9a27e };
}

Editor::Editor (Processor& p)
    : AudioProcessorEditor (p),
      owner (p),
      keyboard (p.keyboard(), juce::MidiKeyboardComponent::horizontalKeyboard)
{
    style.setColour (juce::Slider::rotarySliderFillColourId, accent);
    style.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff2a2e33));
    style.setColour (juce::Slider::thumbColourId, textColour);
    style.setColour (juce::Slider::textBoxTextColourId, textColour);
    style.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    style.setColour (juce::Label::textColourId, textColour);
    setLookAndFeel (&style);

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto& d = ekaterina::parameterDescriptions[i];
        auto& knob = knobs[i];
        knob.slider.setDoubleClickReturnValue (true, d.range.defaultValue);
        knob.slider.setPopupDisplayEnabled (false, false, nullptr);
        knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.state(), d.id, knob.slider);
        knob.label.setText (d.name, juce::dontSendNotification);
        knob.label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (knob.slider);
        addAndMakeVisible (knob.label);
    }

    status.setColour (juce::Label::textColourId, dim);
    status.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (status);

    keyboard.setAvailableRange (21, 108);
    keyboard.setOctaveForMiddleC (5);
    addAndMakeVisible (keyboard);

    setResizable (true, true);
    setResizeLimits (640, 360, 1600, 900);
    setSize (860, 420);
    timerCallback();
    startTimerHz (4);
}

Editor::~Editor()
{
    setLookAndFeel (nullptr);
}

void Editor::timerCallback()
{
    status.setText (owner.loadStatus(), juce::dontSendNotification);
    const auto name = owner.presetName();
    if (name != shownPreset)
    {
        shownPreset = name;
        repaint (0, 0, getWidth(), 70);
    }
}

void Editor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (textColour);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("Ekaterina", 24, 16, 300, 30, juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (shownPreset, 24, 44, 300, 20, juce::Justification::centredLeft);
}

void Editor::resized()
{
    auto area = getLocalBounds().reduced (24, 16);
    auto header = area.removeFromTop (52);
    status.setBounds (header.removeFromRight (header.getWidth() / 2));

    const int whiteKeys = 52;
    keyboard.setBounds (area.removeFromBottom (juce::jlimit (90, 180, area.getHeight() / 3)));
    keyboard.setKeyWidth (float (keyboard.getWidth()) / float (whiteKeys));
    area.removeFromBottom (12);

    const int side = juce::jmin (150, area.getWidth() / int (knobs.size()) - 12, area.getHeight() - 22 - 26);
    const int cellHeight = 22 + side + 26;
    auto row = area.withSizeKeepingCentre (area.getWidth(), cellHeight);
    const int width = row.getWidth() / int (knobs.size());
    for (auto& knob : knobs)
    {
        auto cell = row.removeFromLeft (width);
        auto column = cell.withSizeKeepingCentre (juce::jmax (side, 90), cellHeight);
        knob.label.setBounds (column.removeFromTop (22));
        knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, column.getWidth(), 22);
        knob.slider.setBounds (column);
    }
}
