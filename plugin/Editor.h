#pragma once

#include "Eclipse.h"
#include "Processor.h"
#include "Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

class Editor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    static constexpr int baseWidth = 1180;
    static constexpr int baseHeight = 740;

    explicit Editor (Processor&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void showEffects (bool on);
    void tick (float seconds);

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { browser.setDropping (true); }
    void fileDragExit (const juce::StringArray&) override { browser.setDropping (false); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    struct Canvas final : juce::Component
    {
        explicit Canvas (Editor& e) : editor (e) {}
        void paint (juce::Graphics& g) override { editor.paintCanvas (g); }
        Editor& editor;
    };

    struct NamePlate final : juce::Component
    {
        void paint (juce::Graphics&) override;
        juce::String name;
        juce::String description;
        juce::String notice;
    };

    void timerCallback() override;
    void paintCanvas (juce::Graphics&);
    const Processor::Preset* currentPreset() const;

    Processor& owner;
    Canvas canvas;
    Browser browser;
    Eclipse eclipse;
    NamePlate plate;
    ArrowButton previous;
    ArrowButton next;
    TextButton play;
    TextButton effectsTab;
    TextButton rootDown;
    TextButton rootUp;
    LevelSlider volume;
    Keyboard keyboard;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<EffectModule>> modules;
    juce::Colour accent { look::accentFor ("Keys") };
    std::array<int, 128> seenHits {};
    bool effectsShown = false;
    double lastTick = 0.0;
};
