#pragma once

#include "Convolver.h"
#include "Equalizer.h"
#include "Pages.h"

#include <array>
#include <utility>
#include <vector>

/** A ready curve. What it does not mention goes back to flat. */
struct EqPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> knobs;

    static const std::vector<EqPreset>& all();
    static void flatten (Processor&);
    void apply (Processor&) const;
    bool isIn (const Processor&) const;
    /** The band it is about, the one to show first. */
    int mainBand() const { return knobs.front().first[2] - '1'; }
};

/** The spectrum of what is heard, ready to draw. */
class Spectrum
{
public:
    static constexpr int columns = 416;

    /** True when the picture changed. */
    bool follow (const Scope&, double sampleRate, float seconds);
    float at (int column) const { return shown[size_t (column)]; }
    /** From 0 to 1, against the loudest frequency of the last moments: quiet sounds show their shape too. */
    float glow (int column) const { return juce::jlimit (0.0f, 1.0f, 1.0f + (at (column) - loudest) / 40.0f); }
    static constexpr float lowest = -84.0f;

private:
    static constexpr float quietest = -46.0f;
    static constexpr int order = 13;
    static constexpr int length = 1 << order;

    ekaterina::Fourier fourier { order };
    std::vector<float> window;
    std::vector<float> time = std::vector<float> (size_t (length));
    std::vector<float> bins = std::vector<float> (size_t (length));
    std::vector<float> power = std::vector<float> (size_t (length / 2));
    std::array<float, size_t (columns)> shown = [] { std::array<float, size_t (columns)> a {}; a.fill (lowest); return a; }();
    uint32_t seen = 0;
    float still = 0.0f;
    float loudest = quietest;
};

/** The curve of the EQ over the live spectrum. Each band is a point: drag it, scroll for its width, double-click to switch it. */
class EqGraph final : public juce::Component
{
public:
    explicit EqGraph (Processor&);
    ~EqGraph() override;

    void follow (float seconds);
    void setAccent (juce::Colour c) { accent = c; }
    int chosenBand() const { return chosen; }
    void choose (int band);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Point<float> placeOf (int band) const;
    float xOf (float hz) const;
    /** The bottom edge is silence. */
    float yOf (float decibels) const;

private:
    enum Field { on, frequency, height, width };

    juce::RangedAudioParameter& knob (int band, Field field) const { return *knobs[size_t (2 + 4 * band + field)]; }
    juce::RangedAudioParameter& power() const { return *knobs[0]; }
    float hzAt (float x) const;
    /** Where a gain knob stands when its point is here. */
    float knobAt (float y) const;
    int find (juce::Point<float>) const;
    void point (int band);
    void release();
    void change (std::initializer_list<std::pair<juce::RangedAudioParameter*, float>>);
    void showMenu (int band);
    juce::String reading (int band) const;
    void paintHeat (juce::Graphics&, juce::Rectangle<float> screen);

    Processor& owner;
    std::vector<juce::RangedAudioParameter*> knobs;
    std::vector<float> values;
    ekaterina::EqSettings settings;
    Spectrum spectrum;
    juce::Image heat { juce::Image::ARGB, Spectrum::columns, 1, true };
    int chosen = 2;
    int hovered = -1;
    int held = -1;
    bool moved = false;
    float wheel = 0.0f;
    juce::Point<float> last;
    juce::Point<float> place;
    juce::Colour accent { look::accentFor ("Keys") };
};

class EqPanel final : public Panel
{
public:
    explicit EqPanel (Processor&);

    void advance (float seconds) override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    void showBand();
    void dim();

    EqGraph graph;
    MenuButton presets;
    juce::RangedAudioParameter& power;
    std::array<Knob*, ekaterina::eqBandCount> frequencies {};
    std::array<juce::Component*, ekaterina::eqBandCount> heights {};
    std::array<Knob*, ekaterina::eqBandCount> widths {};
    int shown = -1;
    bool wasOn = false;
};

class EqPage final : public Page
{
public:
    explicit EqPage (Processor&);
    void resized() override;
};
