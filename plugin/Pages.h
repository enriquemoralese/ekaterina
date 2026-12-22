#pragma once

#include "Widgets.h"

/** A titled panel that owns its knobs, menus and switches. */
class Panel : public juce::Component
{
public:
    Panel (Processor&, const juce::String& title);

    void setAccent (juce::Colour c);
    void paint (juce::Graphics&) override;
    virtual void advance (float seconds);

protected:
    Knob& addKnob (const juce::String& id, const juce::String& label);
    ChoiceButton& addChoice (const juce::String& id, int choices, const juce::String& prefix = {});
    SwitchButton& addSwitch (const juce::String& id, const juce::String& label);
    void placeKnobs (juce::Rectangle<int> row, int widest = 84);

    Processor& owner;
    juce::String title;
    juce::Colour accent { 0xffe3a869 };
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<ChoiceButton>> choices;
    std::vector<std::unique_ptr<SwitchButton>> switches;
};

class Page : public juce::Component
{
public:
    void setAccent (juce::Colour c);
    void advance (float seconds);

protected:
    template <typename T, typename... Arguments>
    T& add (Arguments&&... arguments)
    {
        auto made = std::make_unique<T> (std::forward<Arguments> (arguments)...);
        auto& reference = *made;
        addAndMakeVisible (reference);
        panels.push_back (std::move (made));
        return reference;
    }

    std::vector<std::unique_ptr<Panel>> panels;
};

class SoundPage final : public Page
{
public:
    explicit SoundPage (Processor&);
    void resized() override;
};

class MotionPage final : public Page
{
public:
    explicit MotionPage (Processor&);
    void resized() override;
};

/** Asks for a name before saving the current sound. */
class SaveBox final : public juce::Component
{
public:
    explicit SaveBox (Processor&);

    void open();
    void close();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (380, 172); }
    void save();

    Processor& owner;
    juce::TextEditor name;
    TextButton confirm;
    TextButton cancel;
};
