#pragma once

#include "Pages.h"

#include <memory>
#include <vector>

/** The voices on the left of the Samples page, by kind. */
class VoiceBrowser final : public juce::Component
{
public:
    explicit VoiceBrowser (Processor& p) : owner (p) { setTitle ("Voices"); }

    void refresh();
    void setAccent (juce::Colour c);
    void setDropping (bool on);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct Row
    {
        juce::String text;
        juce::String detail;
        bool heading = false;
        bool mine = false;
        int top = 0;
        int height = 0;
    };

    static constexpr int dropHeight = 104;

    void arrange();
    int rowAt (juce::Point<int>) const;
    int listHeight() const { return getHeight() - dropHeight - 8; }

    Processor& owner;
    std::vector<Row> rows;
    juce::String shown;
    int version = -1;
    int hovered = -1;
    float scroll = 0.0f;
    bool dropping = false;
    juce::Colour accent { 0xffb79ce0 };
};

/** One of several buttons in a row, tied to a stepped parameter. */
class Segments final : public juce::Component
{
public:
    Segments (Processor&, const juce::String& id, int count);

    void refresh();
    void setAccent (juce::Colour c);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::RangedAudioParameter& parameter;
    int count;
    int chosen = -1;
    juce::Colour accent { 0xffb79ce0 };
};

/** The recording with its cuts. Click one to hear it. */
class WavePanel final : public Panel
{
public:
    explicit WavePanel (Processor&);

    void advance (float seconds) override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    struct Tile
    {
        int slice = 0;
        juce::Rectangle<float> area;
        juce::Path wave;
        juce::String name;
        juce::String key;
    };

    void arrange();
    void turnBank (int direction);
    int banks() const;
    int bank() const { return chosen / ekaterina::bankSize; }

    std::shared_ptr<const ekaterina::VocalKit> kit;
    std::vector<Tile> tiles;
    int chosen = 0;
    int mode = -1;
    int hovered = -1;
    int playing = -1;
    float place = 0.0f;
    juce::String name;
    juce::String description;
    juce::String notice;
    juce::String trouble;
    bool byPhrase = false;
    int version = -1;
    ArrowButton before;
    ArrowButton after;
    TextButton cutting;
};

/** How the keys play the voice, and the chop machine. */
class ModePanel final : public Panel
{
public:
    explicit ModePanel (Processor&);

    void advance (float seconds) override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void setTint (juce::Colour c);

private:
    struct Handle final : juce::Component
    {
        explicit Handle (Processor& p) : owner (p) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); setTitle ("Drag the chop to the song"); }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { dragging = false; }
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        Processor& owner;
        juce::Colour accent { 0xffb79ce0 };
        bool dragging = false;
    };

    struct Roll final : juce::Component
    {
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        std::function<void()> action;
        juce::Colour accent { 0xffb79ce0 };
    };

    juce::Rectangle<float> grid() const;

    Segments modes;
    Roll roll;
    Handle handle;
    std::shared_ptr<const ekaterina::VocalKit> kit;
    ekaterina::ChopPattern pattern;
    std::array<float, 5> patternFor {};
    float step = -1.0f;
    int mode = -1;
};

class SamplesPage final : public Page
{
public:
    explicit SamplesPage (Processor&);
    void resized() override;
    void tick (float seconds, juce::Colour c);
    void paint (juce::Graphics&) override;

private:
    Segments heard;
    WavePanel& wave;
    ModePanel& mode;
};
