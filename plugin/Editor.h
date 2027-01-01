#pragma once

#include "Eclipse.h"
#include "EqPage.h"
#include "MovesPage.h"
#include "Pages.h"
#include "Processor.h"
#include "Samples.h"
#include "Settings.h"
#include "Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

class Editor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public juce::DragAndDropContainer, private juce::Timer
{
public:
    static constexpr int baseWidth = 1180;
    static constexpr int baseHeight = 790;

    enum class View { play, sound, motion, effects, moves, eq, samples };

    explicit Editor (Processor&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void show (View v);
    void search (const juce::String& text) { browser.setQuery (text); }
    void askForName() { saveBox.open(); }
    void closeNameBox() { saveBox.close(); }
    void showSettings (bool open);
    bool settingsShown() const { return settings.isVisible(); }
    void tick (float seconds);
    /** What the open page tells the user right now, empty when nothing is shown. */
    juce::String shownMessage() const;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override { fileDragMove (files, x, y); }
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    /** True while something is heard, and for a moment after. */
    bool isSounding() const;
    /** True when the open page only drifts, so it can be drawn less often. */
    bool isResting() const;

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

    struct MessageLine final : juce::Component
    {
        void paint (juce::Graphics&) override;
        juce::String text;
    };

    void timerCallback() override;
    void paintCanvas (juce::Graphics&);
    const Processor::Preset* currentPreset() const;
    bool dropsSpace (int x, int y) const;
    void placeColumn();
    /** True when it repainted the window in new colours. */
    bool followTheme();

    Processor& owner;
    Canvas canvas;
    Browser browser;
    Eclipse eclipse;
    NamePlate plate;
    MessageLine message;
    ArrowButton previous;
    ArrowButton next;
    std::array<std::unique_ptr<TextButton>, 7> tabs;
    ArrowButton undoButton;
    ArrowButton redoButton;
    TextButton saveButton;
    TextButton settingsButton;
    SettingsPanel settings;
    SoundPage soundPage;
    MotionPage motionPage;
    MovesPage movesPage;
    EqPage eqPage;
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
    double lastColours = 0.0;
    double lastSound = -1.0e9;
    float eclipseWait = 0.0f;
    juce::Colour eclipseAccent;
    float eclipseLight = 0.0f;
    float shownLight = 0.0f;
    bool coloursMoved = false;
};
