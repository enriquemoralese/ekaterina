#include "Widgets.h"

#include <cmath>

namespace look
{
juce::Colour accentFor (const juce::String& category)
{
    if (category == "Pads")
        return juce::Colour (0xffd27f8f);
    if (category == "Bells")
        return juce::Colour (0xff8ec9d8);
    if (category == "Mine")
        return juce::Colour (0xffb9c79a);
    return juce::Colour (0xffe3a869);
}

juce::Font font (float size, bool strong)
{
    return juce::Font (juce::FontOptions ("Avenir Next", strong ? "Demi Bold" : "Medium", size));
}

juce::Font title (float size) { return juce::Font (juce::FontOptions ("Avenir Next", "Regular", size)); }
}

namespace
{
constexpr float dialStart = juce::MathConstants<float>::pi * 1.25f;
constexpr float dialEnd = juce::MathConstants<float>::pi * 2.75f;

juce::RangedAudioParameter& find (Processor& p, const juce::String& id)
{
    auto* parameter = p.state().getParameter (id);
    jassert (parameter != nullptr);
    return *parameter;
}
}

Knob::Knob (Processor& p, const juce::String& id, const juce::String& label)
    : parameter (find (p, id)), name (label), attachment (parameter, dial)
{
    dial.setMouseDragSensitivity (180);
    dial.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    dial.setTitle (label);
    dial.onValueChange = [this] { repaint(); };
    dial.addMouseListener (this, false);
    addAndMakeVisible (dial);
}

void Knob::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void Knob::resized() { dial.setBounds (getLocalBounds().withTrimmedBottom (20)); }

void Knob::paint (juce::Graphics& g)
{
    const auto area = dial.getBounds().toFloat();
    const float size = std::min (area.getWidth(), area.getHeight()) - 6.0f;
    const auto centre = area.getCentre();
    const float r = 0.5f * size;
    const bool active = dial.isMouseOverOrDragging();
    const float place = parameter.getValue();
    const float angle = dialStart + place * (dialEnd - dialStart);
    const juce::PathStrokeType stroke (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    g.setGradientFill (juce::ColourGradient (juce::Colour (active ? 0xff2d2832 : 0xff262129), centre.x, centre.y - r, juce::Colour (0xff131015), centre.x, centre.y + r, false));
    g.fillEllipse (juce::Rectangle<float> (size - 13.0f, size - 13.0f).withCentre (centre));

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, r - 1.5f, r - 1.5f, 0.0f, dialStart, dialEnd, true);
    g.setColour (look::line);
    g.strokePath (track, stroke);

    const auto& range = parameter.getNormalisableRange();
    const float zero = range.start < 0.0f && range.end > 0.0f && parameter.paramID == "air" ? parameter.convertTo0to1 (0.0f) : 0.0f;
    const float from = dialStart + zero * (dialEnd - dialStart);
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, r - 1.5f, r - 1.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
        g.setColour (accent.withAlpha (0.16f));
        g.strokePath (arc, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (arc, stroke);
    }
    const auto tip = centre.getPointOnCircumference (r - 12.0f, angle);
    const auto base = centre.getPointOnCircumference (r - 19.0f, angle);
    g.setColour (look::text);
    g.drawLine ({ base, tip }, 2.2f);

    g.setFont (look::font (13.5f));
    g.setColour (active ? look::text : look::quiet);
    g.drawText (active ? parameter.getCurrentValueAsText() : name, getLocalBounds().removeFromBottom (20), juce::Justification::centred);
}

EffectModule::EffectModule (Processor& p, Kind k, const juce::String& t, const std::vector<std::pair<juce::String, juce::String>>& controls)
    : owner (p), kind (k), title (t)
{
    for (const auto& [id, label] : controls)
    {
        parameters.push_back (&find (p, id));
        knobs.push_back (std::make_unique<Knob> (p, id, label));
        addAndMakeVisible (*knobs.back());
    }
}

float EffectModule::value (size_t control) const { return parameters[control]->getValue(); }

bool EffectModule::isOn() const { return ! canSwitch() || value (0) > 0.001f; }

void EffectModule::setAccent (juce::Colour c)
{
    accent = c;
    for (auto& knob : knobs)
        knob->setAccent (c);
}

void EffectModule::advance (float seconds, float level)
{
    phase += seconds;
    energy = level;
    repaint (0, 0, getWidth(), 164);
}

void EffectModule::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (canSwitch() && e.y < 38 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void EffectModule::mouseUp (const juce::MouseEvent& e)
{
    if (! canSwitch() || e.getMouseDownY() >= 38)
        return;
    auto& amount = *parameters[0];
    const float next = isOn() ? 0.0f : (remembered > 0.01f ? remembered : 0.4f);
    if (isOn())
        remembered = amount.getValue();
    amount.beginChangeGesture();
    amount.setValueNotifyingHost (next);
    amount.endChangeGesture();
}

void EffectModule::resized()
{
    auto area = getLocalBounds().reduced (10, 0).withTrimmedBottom (12);
    auto row = area.removeFromBottom (90);
    const int width = row.getWidth() / int (knobs.size());
    for (auto& knob : knobs)
        knob->setBounds (row.removeFromLeft (width).withSizeKeepingCentre (std::min (width, 84), 90));
}

juce::Path EffectModule::glyph (juce::Rectangle<float> a) const
{
    juce::Path p;
    const float amount = value (0);
    const float second = value (1);
    constexpr int points = 120;
    const float mid = a.getCentreY();
    const float tall = 0.44f * a.getHeight();
    const auto trace = [&] (auto&& f)
    {
        for (int i = 0; i <= points; ++i)
        {
            const float t = float (i) / float (points);
            const juce::Point<float> at { a.getX() + t * a.getWidth(), mid - tall * juce::jlimit (-1.0f, 1.0f, f (t)) };
            i == 0 ? p.startNewSubPath (at) : p.lineTo (at);
        }
    };
    const float turn = juce::MathConstants<float>::twoPi;
    switch (kind)
    {
        case Kind::drive:
            trace ([&] (float t) { const float g = 1.0f + 14.0f * amount; return std::tanh (g * std::sin (turn * (2.0f * t - 0.35f * phase))) / std::tanh (g) * (0.45f + 0.5f * amount); });
            break;
        case Kind::lofi:
            trace ([&] (float t)
            {
                const float steps = 90.0f * std::pow (0.1f, amount);
                const float held = amount > 0.001f ? std::floor (t * steps) / steps : t;
                const float levels = 24.0f * std::pow (0.12f, second * amount);
                return std::round (0.85f * std::sin (turn * (1.6f * held - 0.12f * phase)) * levels) / levels;
            });
            break;
        case Kind::tape:
            trace ([&] (float t) { return 0.5f * std::sin (turn * (5.0f * t + amount * (0.55f * std::sin (turn * t + 1.3f * phase) + 0.3f * std::sin (2.3f * turn * t - 0.9f * phase)))) * (1.0f - 0.55f * second * t) + 0.3f * amount * std::sin (1.1f * phase + 3.0f * t); });
            break;
        case Kind::chorus:
            for (int v = 0; v < 3; ++v)
                trace ([&] (float t) { return 0.62f * std::sin (turn * 1.5f * t + amount * (float (v) - 1.0f) * (1.0f + 0.4f * std::sin ((0.6f + 4.0f * second) * phase + float (v)))) * (0.8f + 0.2f * float (v)); });
            break;
        case Kind::echo:
        {
            const float gap = 0.055f + 0.16f * second;
            float strength = 1.0f;
            for (float t = 0.02f; t < 1.0f && strength > 0.03f; t += gap)
            {
                const float h = strength * tall * (0.92f + 0.08f * std::sin (4.0f * phase - 9.0f * t));
                p.startNewSubPath (a.getX() + t * a.getWidth(), mid - h);
                p.lineTo (a.getX() + t * a.getWidth(), mid + h);
                strength *= t < 0.03f ? std::sqrt (amount) : 0.3f + 0.65f * value (2);
            }
            break;
        }
        case Kind::space:
            for (int i = 0; i < 46; ++i)
            {
                const float t = float (i) / 46.0f;
                const float length = 0.12f + 0.9f * second;
                const float h = tall * std::sqrt (amount) * std::exp (-2.6f * t / length) * (0.62f + 0.38f * std::sin (float ((i * 7919) % 101) + 1.4f * phase));
                p.startNewSubPath (a.getX() + t * a.getWidth(), mid - std::abs (h) - 0.5f);
                p.lineTo (a.getX() + t * a.getWidth(), mid + std::abs (h) + 0.5f);
            }
            break;
        case Kind::pump:
            trace ([&] (float t)
            {
                const float beats = 8.0f / std::pow (2.0f, 1.0f + 3.0f * second);
                const float x = std::min (1.0f, (t * std::max (1.0f, beats) - std::floor (t * std::max (1.0f, beats))) / 0.72f);
                return 0.85f - 1.7f * amount * (1.0f - x * x * (3.0f - 2.0f * x));
            });
            break;
        case Kind::image:
            for (int i = 0; i < 5; ++i)
            {
                const float r = tall * (0.5f + 0.36f * float (i)) * (1.0f + 0.05f * std::sin (1.5f * phase - 0.8f * float (i)) + 0.12f * energy);
                const float open = juce::jlimit (0.05f, 1.45f, 1.45f * second);
                p.addCentredArc (a.getCentreX(), a.getBottom() - 4.0f, 1.5f * r, 1.05f * r, 0.0f, -open, open, true);
            }
            break;
    }
    return p;
}

void EffectModule::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const bool on = isOn();
    g.setColour (look::panel);
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (on ? look::text : look::quiet);
    g.setFont (look::font (15.5f, true));
    g.drawText (title, 16, 10, getWidth() - 60, 22, juce::Justification::centredLeft);
    if (canSwitch())
    {
        const auto dot = juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ area.getRight() - 21.0f, 21.0f });
        if (on)
        {
            g.setColour (accent.withAlpha (0.2f));
            g.fillEllipse (dot.expanded (4.0f));
            g.setColour (accent);
            g.fillEllipse (dot);
        }
        else
        {
            g.setColour (look::quiet);
            g.drawEllipse (dot, 1.3f);
        }
    }
    const auto screen = juce::Rectangle<float> (16.0f, 42.0f, area.getWidth() - 32.0f, 108.0f);
    const auto shape = glyph (screen);
    const juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (screen.expanded (3.0f).toNearestInt());
    if (on)
    {
        g.setColour (accent.withAlpha (0.13f + 0.2f * std::min (1.0f, energy)));
        g.strokePath (shape, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (on ? accent : look::line.brighter (0.25f));
    g.strokePath (shape, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

Browser::Browser (Processor& p) : owner (p) {}

void Browser::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void Browser::setDropping (bool on)
{
    dropping = on;
    if (on)
        category = "Mine";
    repaint();
}

void Browser::refresh()
{
    const auto* active = owner.activePreset();
    const auto now = active != nullptr ? active->name : owner.presetName();
    if (now == shown && version == owner.presetListVersion())
        return;
    shown = now;
    version = owner.presetListVersion();
    for (const auto& p : owner.presetList())
        if (p.name == shown)
            category = p.category;
    const auto list = rows();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i]->name == shown)
        {
            const float top = float (int (i) * rowHeight);
            const float room = float (getHeight() - tabsHeight - (category == "Mine" ? 120 : 0));
            scroll = juce::jlimit (top + float (rowHeight) - room, top, scroll);
        }
    clampScroll();
    repaint();
}

std::vector<const Processor::Preset*> Browser::rows() const
{
    std::vector<const Processor::Preset*> list;
    for (const auto& p : owner.presetList())
        if (p.category == category)
            list.push_back (&p);
    return list;
}

juce::Rectangle<int> Browser::dropArea() const { return category == "Mine" ? getLocalBounds().removeFromBottom (112).reduced (2, 6) : juce::Rectangle<int>(); }

void Browser::clampScroll()
{
    const int room = getHeight() - tabsHeight - (category == "Mine" ? 120 : 0);
    scroll = juce::jlimit (0.0f, float (std::max (0, int (rows().size()) * rowHeight - room)), scroll);
}

int Browser::rowAt (juce::Point<int> at) const
{
    if (at.y < tabsHeight || dropArea().contains (at))
        return -1;
    const int row = int ((float (at.y - tabsHeight) + scroll) / float (rowHeight));
    return row >= 0 && row < int (rows().size()) ? row : -1;
}

void Browser::mouseMove (const juce::MouseEvent& e)
{
    const int row = rowAt (e.getPosition());
    setMouseCursor (row >= 0 || e.y < tabsHeight ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (row != hovered)
    {
        hovered = row;
        repaint();
    }
}

void Browser::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void Browser::mouseDown (const juce::MouseEvent& e)
{
    if (e.y < tabsHeight)
    {
        category = juce::StringArray { "Keys", "Pads", "Bells", "Mine" }[juce::jlimit (0, 3, e.x * 4 / std::max (1, getWidth()))];
        scroll = 0.0f;
        repaint();
        return;
    }
    if (const int row = rowAt (e.getPosition()); row >= 0)
        owner.choosePreset (rows()[size_t (row)]->name);
}

void Browser::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    scroll -= 220.0f * wheel.deltaY;
    clampScroll();
    repaint();
}

void Browser::paint (juce::Graphics& g)
{
    const juce::StringArray tabs { "Keys", "Pads", "Bells", "Mine" };
    const float width = float (getWidth()) / 4.0f;
    for (int i = 0; i < tabs.size(); ++i)
    {
        const juce::Rectangle<float> cell (width * float (i), 0.0f, width, float (tabsHeight) - 8.0f);
        const bool on = tabs[i] == category;
        g.setColour (on ? look::text : look::quiet);
        g.setFont (look::font (15.0f, on));
        g.drawText (tabs[i], cell, juce::Justification::centred);
        if (on)
        {
            g.setColour (look::accentFor (category));
            g.fillRoundedRectangle (cell.withTop (cell.getBottom() - 3.0f).withSizeKeepingCentre (26.0f, 2.5f), 1.2f);
        }
    }
    const auto drop = dropArea();
    const auto list = rows();
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (0, tabsHeight, getWidth(), getHeight() - tabsHeight - (drop.isEmpty() ? 0 : 120));
        for (size_t i = 0; i < list.size(); ++i)
        {
            const auto row = juce::Rectangle<float> (0.0f, float (tabsHeight + int (i) * rowHeight) - scroll, float (getWidth()), float (rowHeight));
            const bool chosen = list[i]->name == shown;
            if (chosen || int (i) == hovered)
            {
                g.setColour (chosen ? accent.withAlpha (0.15f) : look::panel);
                g.fillRoundedRectangle (row.reduced (2.0f), 8.0f);
            }
            g.setColour (chosen ? look::text : look::text.withAlpha (0.78f));
            g.setFont (look::font (16.0f, chosen));
            g.drawText (list[i]->name, row.withTrimmedLeft (16.0f).withTrimmedRight (30.0f), juce::Justification::centredLeft);
            if (chosen)
            {
                g.setColour (accent);
                g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ row.getRight() - 18.0f, row.getCentreY() }));
            }
        }
    }
    if (drop.isEmpty())
        return;
    juce::Path outline;
    outline.addRoundedRectangle (drop.toFloat(), 10.0f);
    if (dropping)
    {
        g.setColour (accent.withAlpha (0.18f));
        g.fillPath (outline);
    }
    juce::Path dashed;
    const float dashes[] { 5.0f, 5.0f };
    juce::PathStrokeType (1.3f).createDashedStroke (dashed, outline, dashes, 2);
    g.setColour (dropping ? accent : look::quiet.withAlpha (0.6f));
    g.fillPath (dashed);
    g.setColour (look::text);
    g.setFont (look::font (15.0f, true));
    g.drawText (dropping ? "Let go to play it" : "Drop a sound here", drop.withTrimmedBottom (drop.getHeight() / 2 - 2), juce::Justification::centredBottom);
    g.setColour (look::quiet);
    g.setFont (look::font (13.0f));
    g.drawText ("WAV, AIFF, FLAC or MP3", drop.withTrimmedTop (drop.getHeight() / 2 + 4), juce::Justification::centredTop);
}

Keyboard::Keyboard (Processor& p) : juce::MidiKeyboardComponent (p.keyboard(), juce::MidiKeyboardComponent::horizontalKeyboard), owner (p)
{
    setAvailableRange (24, 107);
    setOctaveForMiddleC (5);
    setScrollButtonsVisible (false);
    setWantsKeyboardFocus (false);
    clearKeyMappings();
    setColour (whiteNoteColourId, look::background);
    setColour (blackNoteColourId, look::background);
    setColour (shadowColourId, juce::Colours::transparentBlack);
    setColour (keySeparatorLineColourId, juce::Colours::transparentBlack);
}

void Keyboard::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void Keyboard::followHost()
{
    for (int note = 0; note < 128; ++note)
        if (const bool now = owner.noteLevel (note) > 0.0f; now != lit[size_t (note)])
        {
            lit[size_t (note)] = now;
            repaint (getRectangleForKey (note).getSmallestIntegerContainer().expanded (1));
        }
}

void Keyboard::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour, juce::Colour)
{
    const bool on = down || lit[size_t (note)];
    const auto key = area.reduced (0.9f, 0.0f);
    juce::Path shape;
    shape.addRoundedRectangle (key.getX(), key.getY(), key.getWidth(), key.getHeight(), 4.0f, 4.0f, false, false, true, true);
    const auto top = on ? accent.withMultipliedBrightness (0.55f) : juce::Colour (over ? 0xff3a343f : 0xff2b262f);
    const auto bottom = on ? accent.brighter (0.35f) : juce::Colour (over ? 0xff504957 : 0xff403946);
    g.setGradientFill (juce::ColourGradient (top, 0.0f, key.getY(), bottom, 0.0f, key.getBottom(), false));
    g.fillPath (shape);
    if (note % 12 == 0)
    {
        g.setColour (on ? look::background : look::quiet);
        g.setFont (look::font (12.0f));
        g.drawText ("C" + juce::String (note / 12), key.withTrimmedBottom (5.0f), juce::Justification::centredBottom);
    }
}

void Keyboard::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour)
{
    const bool on = down || lit[size_t (note)];
    juce::Path shape;
    shape.addRoundedRectangle (area.getX(), area.getY(), area.getWidth(), area.getHeight(), 3.0f, 3.0f, false, false, true, true);
    g.setGradientFill (juce::ColourGradient (on ? accent.withMultipliedBrightness (0.4f) : juce::Colour (0xff09070a), 0.0f, area.getY(),
                                             on ? accent : juce::Colour (over ? 0xff2a252e : 0xff171319), 0.0f, area.getBottom(), false));
    g.fillPath (shape);
}

TextButton::TextButton (const juce::String& l, std::function<void()> a) : label (l), action (std::move (a))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (l);
}

void TextButton::setOn (bool shouldBeOn, juce::Colour c)
{
    if (on == shouldBeOn && accent == c)
        return;
    on = shouldBeOn;
    accent = c;
    repaint();
}

void TextButton::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    if (on)
    {
        g.setColour (accent.withAlpha (0.17f));
        g.fillRoundedRectangle (area, 0.5f * area.getHeight());
    }
    g.setColour (on || isMouseOver() ? look::text : look::quiet);
    g.setFont (look::font (15.0f, on));
    g.drawText (label, area, juce::Justification::centred);
}

ArrowButton::ArrowButton (bool pointsRight, std::function<void()> a) : right (pointsRight), action (std::move (a))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (right ? "Next sound" : "Previous sound");
}

void ArrowButton::paint (juce::Graphics& g)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float d = right ? 5.0f : -5.0f;
    juce::Path p;
    p.startNewSubPath (c.x - 0.6f * d, c.y - 9.0f);
    p.lineTo (c.x + d, c.y);
    p.lineTo (c.x - 0.6f * d, c.y + 9.0f);
    g.setColour (isMouseOver() ? look::text : look::text.withAlpha (0.6f));
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

LevelSlider::LevelSlider (Processor& p) : parameter (find (p, "volume")), attachment (parameter, slider)
{
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.setTitle ("Volume");
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
}

void LevelSlider::setLevel (float peak, juce::Colour c)
{
    const float shown = peak > 1.0e-5f ? juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (peak) / 54.0f) : 0.0f;
    const float next = std::max (shown, level * 0.93f);
    if (std::abs (next - level) < 1.0e-3f && accent == c)
        return;
    level = next;
    accent = c;
    repaint();
}

void LevelSlider::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (slider.isMouseOverOrDragging() ? look::text : look::quiet);
    g.setFont (look::font (13.0f));
    g.drawText (slider.isMouseOverOrDragging() ? parameter.getCurrentValueAsText() : juce::String ("Volume"), area.removeFromLeft (62.0f), juce::Justification::centredLeft);
    const auto bar = area.withSizeKeepingCentre (area.getWidth(), 4.0f);
    g.setColour (look::line);
    g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * level), 2.0f);
    g.setColour (look::text);
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ bar.getX() + 6.0f + parameter.getValue() * (bar.getWidth() - 12.0f), bar.getCentreY() }));
}
