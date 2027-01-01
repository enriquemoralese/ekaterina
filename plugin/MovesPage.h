#pragma once

#include "Pages.h"

/** The bars of the song, with the stretches where an effect moves by itself. */
class MoveGraph final : public juce::Component
{
public:
    static constexpr int barsShown = 64;
    static constexpr int usualBars = 8;
    static constexpr int page = 8;

    MoveGraph (Processor&, ekaterina::MoveKind);
    ~MoveGraph() override;

    void follow();
    void setAccent (juce::Colour c) { accent = c; }
    void setLit (bool);
    /** The section the menu talks about, or -1. */
    int chosenSection() const noexcept { return chosen; }
    bool chosenClears() const { return chosen < 0 || lane[size_t (chosen)].clears; }
    void turn (bool clears);
    int firstBar() const noexcept { return first; }
    /** Called when the wheel shows other bars. */
    std::function<void (int)> onScroll;
    std::function<void()> onAdd;
    void showFrom (int bar);
    /** Where the left edge of a bar is, counted from 0. */
    float xOf (double bar) const;
    juce::Rectangle<float> screen() const;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Grip { none, start, end, body };

    struct Spot
    {
        int section = -1;
        Grip grip = Grip::none;
    };

    Spot find (juce::Point<float>) const;
    double barAt (float x) const;
    void add (int bar);
    void remove (int section);
    void store();
    void release();

    Processor& owner;
    ekaterina::MoveKind kind;
    ekaterina::MoveLane lane;
    juce::Colour accent { look::accentFor ("Keys") };
    int chosen = -1;
    Spot held;
    ekaterina::MoveLane before;
    double grabbed = 0.0;
    bool changed = false;
    bool fresh = false;
    bool lit = true;
    int first = 0;
    float wheel = 0.0f;
    double songBar = -1.0;
};

class MovePanel final : public Panel
{
public:
    MovePanel (Processor&, ekaterina::MoveKind, const juce::String& title, const juce::String& what);

    MoveGraph& graph() noexcept { return bars; }
    void advance (float seconds) override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    juce::String what;
    juce::RangedAudioParameter& power;
    MoveGraph bars;
    MenuButton way;
    bool wasOn = true;
};

class MovesPage final : public Page
{
public:
    explicit MovesPage (Processor&);
    void resized() override;
};
