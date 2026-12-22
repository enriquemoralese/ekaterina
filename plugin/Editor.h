#pragma once

#include "Eclipse.h"
#include "Pages.h"
#include "Processor.h"
#include "Samples.h"
#include "Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

class Editor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public juce::DragAndDropContainer, private juce::Timer
{
public:
    static constexpr int baseWidth = 1180;
    static constexpr int baseHeight = 790;

    enum class View { play, sound, motion, effects, samples };

    explicit Editor (Processor&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void show (View v);
    void search (const juce::String& text) { browser.setQuery (text); }
    void askForName() { saveBox.open(); }
    void closeNameBox() { saveBox.close(); }
    void tick (float seconds);

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override { fileDragMove (files, x, y); }
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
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
    bool dropsSpace (int x, int y) const;
    void showQualityMenu();

    Processor& owner;
    Canvas canvas;
    Browser browser;
    Eclipse eclipse;
    NamePlate plate;
    ArrowButton previous;
    ArrowButton next;
    std::array<std::unique_ptr<TextButton>, 5> tabs;
    TextButton undoButton;
    TextButton redoButton;
    TextButton sideButton;
    TextButton saveButton;
    TextButton qualityButton;
    SoundPage soundPage;
    MotionPage motionPage;
    SamplesPage samplesPage;
    VoiceBrowser voiceBrowser;
    std::vector<std::unique_ptr<SourceChip>> chips;
    Strip bendStrip;
    Strip wheelStrip;
    SaveBox saveBox;
    juce::LookAndFeel_V4 menuLook;
    TextButton rootDown;
    TextButton rootUp;
    LevelSlider volume;
    Keyboard keyboard;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<EffectModule>> modules;
    juce::Colour accent { look::accentFor ("Keys") };
    std::array<int, 128> seenHits {};
    View view = View::play;
    bool spaceHot = false;
    juce::String rootChecked;
    bool rootKnown = false;
    double lastTick = 0.0;
};
