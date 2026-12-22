#pragma once

#include "Processor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace look
{
inline constexpr float backgroundRed = 12.0f;
inline constexpr float backgroundGreen = 10.0f;
inline constexpr float backgroundBlue = 13.0f;
inline const juce::Colour background { 0xff0c0a0d };
inline const juce::Colour panel { 0xff151217 };
inline const juce::Colour line { 0xff2b2630 };
inline const juce::Colour text { 0xffeee8e1 };
inline const juce::Colour quiet { 0xffa29aa3 };

juce::Colour accentFor (const juce::String& category);
juce::Font font (float size, bool strong = false);
juce::Font title (float size);
}

class Knob final : public juce::Component
{
public:
    Knob (Processor&, const juce::String& id, const juce::String& label);

    void setAccent (juce::Colour c);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    struct Dial final : juce::Slider
    {
        Dial() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox) {}
        void paint (juce::Graphics&) override {}
    };

    juce::RangedAudioParameter& parameter;
    juce::String name;
    Dial dial;
    juce::SliderParameterAttachment attachment;
    juce::Colour accent { 0xffe3a869 };
};

class EffectModule final : public juce::Component
{
public:
    enum class Kind { drive, lofi, tape, chorus, echo, space, pump, image };

    EffectModule (Processor&, Kind, const juce::String& title, const std::vector<std::pair<juce::String, juce::String>>& controls);

    void setAccent (juce::Colour c);
    void advance (float seconds, float level);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    float value (size_t control) const;
    bool isOn() const;
    bool canSwitch() const { return kind != Kind::image; }
    juce::Path glyph (juce::Rectangle<float> area) const;

    Processor& owner;
    Kind kind;
    juce::String title;
    std::vector<juce::RangedAudioParameter*> parameters;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Colour accent { 0xffe3a869 };
    float phase = 0.0f;
    float energy = 0.0f;
    float remembered = 0.0f;
};

class Browser final : public juce::Component
{
public:
    explicit Browser (Processor&);

    void refresh();
    void setAccent (juce::Colour c);
    void setDropping (bool on);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr int tabsHeight = 46;
    static constexpr int rowHeight = 44;

    std::vector<const Processor::Preset*> rows() const;
    juce::Rectangle<int> dropArea() const;
    int rowAt (juce::Point<int>) const;
    void clampScroll();

    Processor& owner;
    juce::String category { "Keys" };
    juce::String shown;
    int version = -1;
    int hovered = -1;
    float scroll = 0.0f;
    bool dropping = false;
    juce::Colour accent { 0xffe3a869 };
};

class Keyboard final : public juce::MidiKeyboardComponent
{
public:
    explicit Keyboard (Processor&);

    void setAccent (juce::Colour c);
    void followHost();

private:
    void drawWhiteNote (int, juce::Graphics&, juce::Rectangle<float>, bool, bool, juce::Colour, juce::Colour) override;
    void drawBlackNote (int, juce::Graphics&, juce::Rectangle<float>, bool, bool, juce::Colour) override;

    Processor& owner;
    std::array<bool, 128> lit {};
    juce::Colour accent { 0xffe3a869 };
};

class TextButton final : public juce::Component
{
public:
    TextButton (const juce::String& label, std::function<void()> action);

    void setOn (bool shouldBeOn, juce::Colour c);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { action(); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    juce::String label;
    std::function<void()> action;
    bool on = false;
    juce::Colour accent { 0xffe3a869 };
};

class ArrowButton final : public juce::Component
{
public:
    ArrowButton (bool pointsRight, std::function<void()> action);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { action(); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    bool right;
    std::function<void()> action;
};

class LevelSlider final : public juce::Component
{
public:
    explicit LevelSlider (Processor&);

    void setLevel (float peak, juce::Colour c);
    void paint (juce::Graphics&) override;
    void resized() override { slider.setBounds (getLocalBounds()); }

private:
    struct Bar final : juce::Slider
    {
        Bar() : juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox) {}
        void paint (juce::Graphics&) override {}
    };

    juce::RangedAudioParameter& parameter;
    Bar slider;
    juce::SliderParameterAttachment attachment;
    juce::Colour accent { 0xffe3a869 };
    float level = 0.0f;
};
