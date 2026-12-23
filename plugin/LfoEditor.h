#pragma once

#include "Pages.h"

#include <array>

/** One cycle of an LFO, drawn large. Points and bends are dragged; a double click adds or removes a point. */
class WaveGraph final : public juce::Component
{
public:
    explicit WaveGraph (Processor&);
    ~WaveGraph() override;

    void show (int lfo);
    void follow();
    void setAccent (juce::Colour c) { accent = c; }
    juce::String hint() const;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    float xOf (float place) const { return 8.0f + place * (float (getWidth()) - 16.0f); }
    float yOf (float value) const { return 0.5f * float (getHeight()) - value * (0.5f * float (getHeight()) - 9.0f); }

private:
    struct Spot
    {
        enum class Kind { none, point, bend } kind = Kind::none;
        size_t index = 0;
        bool operator== (const Spot&) const = default;
    };

    bool isRandom() const { return shape >= ekaterina::Drawing::shapes; }
    float valueAt (double cycles) const;
    bool bends (size_t i) const;
    juce::Point<float> middle (size_t i) const;
    Spot find (juce::Point<float>) const;
    void point (Spot);
    void publish();
    void release();
    int chosenShape() const;

    Processor& owner;
    int lfo = 0;
    int shape = 0;
    ekaterina::Drawing drawing;
    ekaterina::Drawing kept;
    double cycles = 0.0;
    uint32_t seed = 0;
    Spot hovered;
    Spot held;
    bool inside = false;
    bool moved = false;
    float heldBend = 0.0f;
    float heldFrom = 0.0f;
    juce::Colour accent { look::accentFor ("Keys") };
};

/** Both LFOs in one wide panel. */
class LfoPanel final : public Panel
{
public:
    explicit LfoPanel (Processor&);

    void show (int lfo);
    void advance (float seconds) override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Tab final : public juce::Component
    {
    public:
        Tab (const juce::String& text, std::function<void()> action);
        void set (bool shouldBeOn, juce::Colour c);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { action(); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

    private:
        juce::String label;
        std::function<void()> action;
        bool on = false;
        juce::Colour accent { look::accentFor ("Keys") };
    };

    class ShapeButton final : public juce::Component
    {
    public:
        ShapeButton (int shape, const juce::String& name, std::function<void()> action);
        void set (bool shouldBeOn, juce::Colour c);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { action(); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

    private:
        int shape;
        std::function<void()> action;
        bool on = false;
        juce::Colour accent { look::accentFor ("Keys") };
    };

    void choose (int shape);
    juce::String id (int which, const char* name) const { return "lfo" + juce::String (which + 1) + name; }

    WaveGraph graph;
    std::array<std::unique_ptr<Tab>, 2> tabs;
    std::array<std::unique_ptr<ShapeButton>, 6> shapes;
    int shown = 0;
    juce::String hint;
};
