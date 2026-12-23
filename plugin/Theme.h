#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

/** The colours of the window, shared by every open Ekaterina and by every project. Used from the message thread only. */
namespace theme
{
enum class Name { original, rainbow, neon, psychedelic, holo };

inline constexpr int count = 5;
inline constexpr std::array<const char*, count> names { "Default", "Rainbow", "Neon", "Psychedelic", "Holo" };
inline constexpr float usualBrightness = 0.8f;
inline constexpr float usualSpeed = 0.18f;
/** The component every position is measured from. */
inline const juce::String canvasId { "canvas" };

Name chosen();
float brightness();
float speed();
void choose (Name);
void setBrightness (float);
void setSpeed (float);
/** Reads the saved choice. A missing or damaged file gives the original look. */
void load();
enum class Setting { theme, brightness, speed };
/** Writes one setting and leaves the others as the file has them, because another program may have changed them. */
void save (Setting);
juce::File file();
/** Tests keep their settings somewhere else. */
void keepIn (const juce::File&);

/** Moves the colours by the clock, however many windows ask. */
void advance();
bool isMoving();
/** True when the colours on screen are the original ones and nothing is fading. */
bool isPlain();

/** The colour of a theme at a place of the canvas. The original theme answers with the accent. */
juce::Colour shade (Name, juce::Point<float> place, juce::Colour accent);
/** The colour on screen at a point of a component, fades included. */
juce::Colour at (const juce::Component&, juce::Point<float>, juce::Colour accent);
using Change = std::function<juce::Colour (juce::Colour)>;
/** What to paint an accented area with: the plain accent, or a gradient that follows the canvas. */
juce::FillType ink (const juce::Component&, juce::Rectangle<float> area, juce::Colour accent, float alpha = 1.0f, const Change& change = {});
/** A background touched by the light of the theme. */
juce::FillType surface (const juce::Component&, juce::Rectangle<float> area, juce::Colour base, juce::Colour accent);
juce::Colour lit (juce::Colour base, juce::Colour ink);
/** Light around a line. Draws nothing in the original look. */
void glow (juce::Graphics&, const juce::Component&, const juce::Path&, juce::Rectangle<float> area, juce::Colour accent, float reach);
float strength();
}
