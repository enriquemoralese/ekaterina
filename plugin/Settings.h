#pragma once

#include "Widgets.h"

#include <array>

/** Takes the place of the sound list, so every colour is seen on the whole window while it is chosen. */
class SettingsPanel final : public juce::Component
{
public:
    SettingsPanel (Processor&, std::function<void()> close);

    void setAccent (juce::Colour c);
    /** Follows a choice made from another open window. */
    void refresh();
    void choose (theme::Name);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    class Fader final : public juce::Component
    {
    public:
        Fader (const juce::String& name, float usual, theme::Setting setting, std::function<void (float)> changed);
        void setAccent (juce::Colour c) { accent = c; }
        void show (float value);
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        struct Bar final : juce::Slider
        {
            Bar() : juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox) {}
            void paint (juce::Graphics&) override {}
        };
        juce::String label;
        Bar slider;
        juce::Colour accent { look::accentFor ("Keys") };
    };

    juce::Rectangle<int> row (int index) const { return { 8, 78 + index * 48, getWidth() - 16, 46 }; }
    int rowAt (juce::Point<int>) const;

    TextButton done;
    Fader brightness;
    Fader speed;
    Segments quality;
    Segments sides;
    Segments mpe;
    int hovered = -1;
    juce::Colour accent { look::accentFor ("Keys") };
};
