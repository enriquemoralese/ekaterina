#include "Widgets.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace look
{
juce::Colour accentFor (const juce::String& category)
{
    if (category == "Pads")
        return juce::Colour (0xffd27f8f);
    if (category == "Bells")
        return juce::Colour (0xff8ec9d8);
    if (category == "Synths")
        return juce::Colour (0xff9aa3e8);
    if (category == "Bass")
        return juce::Colour (0xffd98b5f);
    if (category == "Duets")
        return juce::Colour (0xff86c9ab);
    if (category == "Mine")
        return juce::Colour (0xffb9c79a);
    if (category == "Samples")
        return juce::Colour (0xffb79ce0);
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

juce::Path heartShape (juce::Rectangle<float> a)
{
    juce::Path p;
    p.startNewSubPath (a.getCentreX(), a.getBottom());
    p.cubicTo (a.getX() - 0.15f * a.getWidth(), a.getY() + 0.5f * a.getHeight(), a.getX() + 0.1f * a.getWidth(), a.getY() - 0.2f * a.getHeight(), a.getCentreX(), a.getY() + 0.27f * a.getHeight());
    p.cubicTo (a.getRight() - 0.1f * a.getWidth(), a.getY() - 0.2f * a.getHeight(), a.getRight() + 0.15f * a.getWidth(), a.getY() + 0.5f * a.getHeight(), a.getCentreX(), a.getBottom());
    p.closeSubPath();
    return p;
}

juce::RangedAudioParameter& find (Processor& p, const juce::String& id) { return knobParameter (p, id); }
}

juce::RangedAudioParameter& knobParameter (Processor& p, const juce::String& id)
{
    auto* parameter = p.state().getParameter (id);
    jassert (parameter != nullptr);
    return *parameter;
}

void setWithGesture (juce::RangedAudioParameter& p, float value)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 (value));
    p.endChangeGesture();
}

juce::String sourceName (ekaterina::Source source) { return ekaterina::sourceNames[size_t (source)]; }

void styleMenus (juce::LookAndFeel& l)
{
    l.setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1c1820));
    l.setColour (juce::PopupMenu::textColourId, look::text);
    l.setColour (juce::PopupMenu::headerTextColourId, look::quiet);
    l.setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a3240));
    l.setColour (juce::PopupMenu::highlightedTextColourId, look::text);
    l.setColour (juce::TextEditor::backgroundColourId, look::panel);
    l.setColour (juce::TextEditor::textColourId, look::text);
    l.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    l.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    l.setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff4a4052));
    l.setColour (juce::CaretComponent::caretColourId, look::text);
}

void paintPower (juce::Graphics& g, const juce::Component& c, bool on, juce::Colour accent)
{
    const auto dot = juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ float (c.getWidth()) - 21.0f, 21.0f });
    if (! on)
    {
        g.setColour (look::quiet);
        g.drawEllipse (dot, 1.3f);
        return;
    }
    const auto colour = theme::at (c, dot.getCentre(), accent);
    g.setColour (colour.withAlpha (0.2f));
    g.fillEllipse (dot.expanded (4.0f));
    g.setColour (colour);
    g.fillEllipse (dot);
}

void paintMenuButton (juce::Graphics& g, const juce::Component& c, const juce::String& text, bool quiet, juce::Colour accent)
{
    auto area = c.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (c.isMouseOver() ? 0xff2f2935 : 0xff231e28));
    g.fillRoundedRectangle (area, 6.0f);
    const auto arrow = area.removeFromRight (20.0f);
    juce::Path p;
    p.addTriangle (arrow.getX() + 3.0f, arrow.getCentreY() - 2.0f, arrow.getX() + 11.0f, arrow.getCentreY() - 2.0f, arrow.getX() + 7.0f, arrow.getCentreY() + 3.0f);
    g.setColour (theme::at (c, p.getBounds().getCentre(), accent));
    g.fillPath (p);
    g.setColour (quiet ? look::quiet : look::text);
    g.setFont (look::font (13.5f));
    g.drawFittedText (text, area.withTrimmedLeft (9.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

Knob::Knob (Processor& p, const juce::String& id, const juce::String& label)
    : owner (p), index (ekaterina::indexOf (std::string_view (id.toRawUTF8()))), parameter (find (p, id)), name (label), dial (parameter), attachment (parameter, dial)
{
    for (size_t i = ekaterina::firstKnobTarget; i < ekaterina::modulationTargets.size(); ++i)
        if (id == ekaterina::modulationTargets[i].id)
            target = i;
    dial.menu = [this] { showMenu(); };
    dial.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    dial.setTitle (label);
    dial.onValueChange = [this] { repaint(); };
    dial.addMouseListener (this, false);
    addAndMakeVisible (dial);
}

void Knob::Dial::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        menu();
        return;
    }
    juce::Slider::mouseDown (e);
    last = e.position;
    place = anchor = Steps::placeOf (steps, parameter, float (getValue()));
    leftAnchor = false;
    free = double (parameter.convertTo0to1 (float (getValue())));
}

void Knob::Dial::mouseDrag (const juce::MouseEvent& e)
{
    if (! turning)
        return;
    const double moved = double ((e.position.x - last.x) - (e.position.y - last.y)) * (reversed ? -1.0 : 1.0);
    last = e.position;
    if (juce::exactlyEqual (moved, 0.0))
        return;
    const auto count = double (steps.values.size());
    if (e.mods.isShiftDown())
    {
        free = juce::jlimit (0.0, 1.0, free + moved / 900.0);
        setValue (double (parameter.convertFrom0to1 (float (free))), juce::sendNotificationSync);
        place = anchor = Steps::placeOf (steps, parameter, float (getValue()));
        leftAnchor = false;
        return;
    }
    place = juce::jlimit (0.0, count - 1.0, place + moved / juce::jlimit (7.5, 16.0, 170.0 / count));
    leftAnchor = leftAnchor || std::abs (place - anchor) >= 0.5 || place <= 0.0 || place >= count - 1.0;
    if (! leftAnchor)
        return;
    goTo (place);
    free = double (parameter.convertTo0to1 (float (getValue())));
}

void Knob::Dial::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (w.isInertial || e.mods.isAnyMouseButtonDown())
        return;
    wheel += double (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY) * (w.isReversed ? -1.0 : 1.0) * (reversed ? -1.0 : 1.0);
    if (std::abs (wheel) < (w.isSmooth ? 0.08 : 0.03))
        return;
    const double from = Steps::placeOf (steps, parameter, float (getValue()));
    const double to = wheel > 0.0 ? std::floor (from + 1.001) : std::ceil (from - 1.001);
    wheel = 0.0;
    const juce::Slider::ScopedDragNotification drag (*this);
    goTo (to);
}

void Knob::countInBeats()
{
    dial.reversed = true;
    alwaysValue = true;
}

void Knob::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void Knob::setHot (bool on)
{
    hot = on;
    repaint();
}

void Knob::setDimmed (bool shouldDim)
{
    if (dimmed != shouldDim)
    {
        dimmed = shouldDim;
        repaint();
    }
}

void Knob::itemDragEnter (const SourceDetails& details)
{
    offered = sourceName (ekaterina::Source (int (details.description)));
    setHot (true);
}

void Knob::itemDropped (const SourceDetails& details)
{
    hot = false;
    const auto source = ekaterina::Source (int (details.description));
    if (owner.addRoute (source, target))
        owner.showNotice (sourceName (source) + " now moves " + name + ". Right-click the knob to remove it.");
    followModulation();
    repaint();
}

void Knob::toggleSource (ekaterina::Source source)
{
    if (owner.routeFor (target, source) > 0)
        owner.clearRoutes (target, source);
    else
        owner.addRoute (source, target);
    followModulation();
}

void Knob::followModulation()
{
    if (target == 0)
        return;
    const bool now = owner.routeFor (target) > 0;
    const float offset = now ? owner.shownOffset (index) : 0.0f;
    const auto by = now ? owner.movedBy (target) : juce::String();
    if (now == routed && by == movers && std::abs (offset - live) < 0.002f)
        return;
    routed = now;
    movers = by;
    live = offset;
    repaint();
}

void Knob::showMenu()
{
    juce::PopupMenu menu;
    if (target > 0)
    {
        juce::PopupMenu sources;
        for (int i = 1; i < int (ekaterina::Source::count); ++i)
            if (const bool moving = owner.routeFor (target, ekaterina::Source (i)) > 0; moving || isEverydaySource (owner, ekaterina::Source (i)))
                sources.addItem (i, sourceName (ekaterina::Source (i)), true, moving);
        menu.addSubMenu ("Move with", sources);
        menu.addItem (100, "Stop moving", owner.routeFor (target) > 0);
    }
    menu.addItem (101, "Reset");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe = juce::Component::SafePointer<Knob> (this)] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;
        if (choice == 100)
            safe->owner.clearRoutes (safe->target);
        else if (choice == 101)
            setWithGesture (safe->parameter, safe->parameter.convertFrom0to1 (safe->parameter.getDefaultValue()));
        else
            safe->toggleSource (ekaterina::Source (choice));
        safe->followModulation();
    });
}

void Knob::useSmallName()
{
    nameSize = 12.0f;
    repaint();
}

void Knob::resized() { dial.setBounds (getLocalBounds().withTrimmedBottom (20)); }

void Knob::paint (juce::Graphics& g)
{
    const auto area = dial.getBounds().toFloat();
    const float size = std::min (area.getWidth(), area.getHeight()) - 11.0f;
    const auto centre = area.getCentre();
    const float r = 0.5f * size;
    const bool active = dial.isMouseOverOrDragging();
    const juce::Graphics::ScopedSaveState saved (g);
    if (dimmed && ! active)
        g.beginTransparencyLayer (0.38f);
    if (hot)
    {
        const auto ring = juce::Rectangle<float> (size + 6.0f, size + 6.0f).withCentre (centre);
        g.setFillType (theme::ink (*this, ring, accent, 0.22f));
        g.fillEllipse (ring);
    }
    const float value = parameter.convertFrom0to1 (parameter.getValue());
    const float place = shownPlace (value);
    const float angle = dialStart + place * (dialEnd - dialStart);
    const juce::PathStrokeType stroke (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    g.setGradientFill (juce::ColourGradient (juce::Colour (active ? 0xff2d2832 : 0xff262129), centre.x, centre.y - r, juce::Colour (0xff131015), centre.x, centre.y + r, false));
    g.fillEllipse (juce::Rectangle<float> (size - 13.0f, size - 13.0f).withCentre (centre));

    juce::Path before;
    juce::Path after;
    juce::Path here;
    for (const float m : dial.steps.marks)
    {
        const float at = shownPlace (m);
        const float a = dialStart + at * (dialEnd - dialStart);
        auto& ticks = std::abs (at - place) < 0.004f ? here : at < place ? before : after;
        ticks.startNewSubPath (centre.getPointOnCircumference (r + 3.0f, a));
        ticks.lineTo (centre.getPointOnCircumference (r + 5.0f, a));
    }
    const juce::PathStrokeType thin (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (look::quiet.withAlpha (0.38f));
    g.strokePath (after, thin);
    g.setColour (look::quiet.withAlpha (0.75f));
    g.strokePath (before, thin);
    g.setColour (look::text);
    g.strokePath (here, thin);

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, r - 1.5f, r - 1.5f, 0.0f, dialStart, dialEnd, true);
    g.setColour (look::line);
    g.strokePath (track, stroke);

    const auto& range = parameter.getNormalisableRange();
    const float zero = range.start < 0.0f && range.end > 0.0f && (parameter.paramID == "air" || parameter.paramID == "blendOctave" || parameter.paramID == "vocalFormant" || parameter.paramID == "vocalLevel" || parameter.paramID.startsWith ("eq")) ? parameter.convertTo0to1 (0.0f) : parameter.paramID == "vocalSpeed" ? parameter.convertTo0to1 (1.0f) : 0.0f;
    const float from = dialStart + zero * (dialEnd - dialStart);
    if (std::abs (angle - from) > 0.01f)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, r - 1.5f, r - 1.5f, 0.0f, std::min (from, angle), std::max (from, angle), true);
        const auto disc = juce::Rectangle<float> (size, size).withCentre (centre);
        theme::glow (g, *this, arc, disc, accent, 9.0f);
        g.setFillType (theme::ink (*this, disc, accent, 0.16f));
        g.strokePath (arc, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFillType (theme::ink (*this, disc, accent));
        g.strokePath (arc, stroke);
    }
    const auto tip = centre.getPointOnCircumference (r - 12.0f, angle);
    const auto base = centre.getPointOnCircumference (r - 19.0f, angle);
    g.setColour (look::text);
    g.drawLine ({ base, tip }, 2.2f);

    if (routed)
    {
        const float moved = ekaterina::moved (ekaterina::parameterDescriptions[index], value, live);
        const float at = dialStart + shownPlace (moved) * (dialEnd - dialStart);
        if (std::abs (at - angle) > 0.01f)
        {
            juce::Path reach;
            reach.addCentredArc (centre.x, centre.y, r + 2.6f, r + 2.6f, 0.0f, std::min (at, angle), std::max (at, angle), true);
            g.setColour (look::text.withAlpha (0.55f));
            g.strokePath (reach, juce::PathStrokeType (1.8f));
        }
        g.setColour (look::text);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (centre.getPointOnCircumference (r + 2.6f, at)));
    }
    if (const auto& by = hot ? offered : movers; by.isNotEmpty())
    {
        g.setFont (look::font (10.5f, true));
        g.setColour (theme::at (*this, { centre.x, centre.y + r }, accent));
        g.drawFittedText (by, juce::Rectangle<float> (float (getWidth()), 13.0f).withCentre ({ centre.x, centre.y + r - 1.0f }).toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }
    g.setFont (look::font (nameSize));
    g.setColour (active ? look::text : look::quiet);
    g.drawText (active || alwaysValue ? parameter.getCurrentValueAsText() : name, getLocalBounds().removeFromBottom (20), juce::Justification::centred);
    if (dimmed && ! active)
        g.endTransparencyLayer();
}

bool isEverydaySource (const Processor& p, ekaterina::Source source)
{
    using ekaterina::Source;
    constexpr std::array everyday { Source::lfo1, Source::lfo2, Source::env1, Source::env2, Source::velocity, Source::wheel, Source::pressure, Source::note, Source::random, Source::vibratoByWheel, Source::vibratoByPressure, Source::none };
    return std::find (everyday.begin(), everyday.end(), source) != everyday.end() || (source == Source::slide && p.knob ("mpe") > 0.5f);
}

Segments::Segments (Processor& p, const juce::String& id, int count)
{
    auto& parameter = knobParameter (p, id);
    for (int i = 0; i < count; ++i)
        names.add (parameter.getText (parameter.convertTo0to1 (float (i)), 40));
    read = [&parameter] { return juce::roundToInt (parameter.convertFrom0to1 (parameter.getValue())); };
    write = [&parameter] (int i) { setWithGesture (parameter, float (i)); };
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (parameter.getName (40));
    refresh();
}

Segments::Segments (const juce::String& title, const juce::StringArray& all, std::function<int()> r, std::function<void (int)> w) : names (all), read (std::move (r)), write (std::move (w))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (title);
    refresh();
}

void Segments::refresh()
{
    if (const int now = read(); now != chosen)
    {
        chosen = now;
        repaint();
    }
}

void Segments::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void Segments::mouseDown (const juce::MouseEvent& e)
{
    write (juce::jlimit (0, names.size() - 1, e.x * names.size() / std::max (1, getWidth())));
    refresh();
}

void Segments::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff231e28));
    g.fillRoundedRectangle (area, 0.5f * area.getHeight());
    const float width = area.getWidth() / float (names.size());
    for (int i = 0; i < names.size(); ++i)
    {
        const auto cell = area.withX (float (i) * width).withWidth (width).reduced (3.0f);
        if (i == chosen)
        {
            g.setFillType (theme::ink (*this, cell, accent, 0.32f + 0.12f * theme::strength()));
            g.fillRoundedRectangle (cell, 0.5f * cell.getHeight());
        }
        g.setColour (i == chosen ? look::text : look::quiet);
        g.setFont (look::font (std::min (14.0f, 0.44f * area.getHeight()), i == chosen));
        g.drawText (names[i], cell, juce::Justification::centred);
    }
}

namespace
{
/** The author reverbs in one submenu per family. */
void addPlaces (juce::PopupMenu& menu, int chosen)
{
    menu.addSeparator();
    const auto& places = ekaterina::authorSpaces;
    for (size_t i = 0; i < places.size();)
    {
        juce::PopupMenu family;
        const juce::String name (places[i].family);
        bool inside = false;
        for (; i < places.size() && name == places[i].family; ++i)
        {
            const bool on = int (i) + 1 == chosen;
            family.addItem (ChoiceButton::firstExtra + int (i), places[i].name, true, on);
            inside = inside || on;
        }
        menu.addSubMenu (name, family, true, nullptr, inside);
    }
}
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
    if (kind == Kind::space)
    {
        selector = std::make_unique<ChoiceButton> (p, "spaceType", Processor::mineSpace + 1);
        selector->allowed = [this] (int choice) { return choice != Processor::mineSpace || owner.spaceName().isNotEmpty(); };
        selector->extraName = [this] { return owner.knob ("spacePlace") > 0.5f ? find (owner, "spacePlace").getCurrentValueAsText() : juce::String(); };
        selector->addExtras = [this] (juce::PopupMenu& menu) { addPlaces (menu, juce::roundToInt (owner.knob ("spacePlace"))); };
        selector->chooseExtra = [this] (int place) { owner.choosePlace (place + 1); };
        selector->refresh();
        addAndMakeVisible (*selector);
    }
    if (isWide())
    {
        selector = std::make_unique<ChoiceButton> (p, "halfTimeLength", int (ekaterina::halfTimeBeats.size()));
        addAndMakeVisible (*selector);
        stretch = isOn() ? 1.0f : 0.0f;
    }
}

EffectModule::~EffectModule() = default;

float EffectModule::value (size_t control) const { return parameters[control]->getValue(); }

bool EffectModule::isOn() const { return ! canSwitch() || value (0) > 0.001f; }

void EffectModule::setAccent (juce::Colour c)
{
    accent = c;
    for (auto& knob : knobs)
        knob->setAccent (c);
    if (selector != nullptr)
        selector->setAccent (c);
}

void EffectModule::advance (float seconds, float level)
{
    phase += seconds;
    energy = level;
    for (auto& knob : knobs)
        knob->followModulation();
    if (selector != nullptr)
        selector->refresh();
    stretch += ((isOn() ? 1.0f : 0.0f) - stretch) * std::min (1.0f, 7.0f * seconds);
    repaint (0, 0, getWidth(), screen().getSmallestIntegerContainer().getBottom() + 4);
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
    const float next = isOn() ? 0.0f : (remembered > 0.01f ? remembered : isWide() ? 1.0f : 0.4f);
    if (isOn())
        remembered = amount.getValue();
    amount.beginChangeGesture();
    amount.setValueNotifyingHost (next);
    amount.endChangeGesture();
}

juce::Rectangle<float> EffectModule::screen() const
{
    const auto area = getLocalBounds().toFloat();
    return isWide() ? area.withTrimmedLeft (16.0f).withTrimmedRight (122.0f).withTrimmedTop (42.0f).withTrimmedBottom (14.0f) : area.reduced (16.0f, 0.0f).withTrimmedTop (42.0f).withTrimmedBottom (110.0f);
}

void EffectModule::resized()
{
    if (isWide())
    {
        selector->setBounds (getWidth() - 134, 9, 96, 25);
        knobs[0]->setBounds (getWidth() - 100, getHeight() - 98, 84, 90);
        return;
    }
    if (selector != nullptr)
        selector->setBounds (74, 9, getWidth() - 112, 25);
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
    const float second = parameters.size() > 1 ? value (1) : 0.0f;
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
        case Kind::halfTime:
        {
            const int bars = int (a.getWidth() / 5.0f);
            for (int i = 0; i < bars; ++i)
            {
                const float t = float (i) / float (bars);
                const float hits = t * (4.0f - 2.0f * stretch);
                const float since = hits - std::floor (hits);
                const float h = tall * std::min (1.0f, 0.25f + 12.0f * since) * std::exp (-3.2f * since) * (0.72f + 0.28f * std::sin (float ((i * 7919) % 101) + 1.2f * phase));
                p.startNewSubPath (a.getX() + 2.5f + 5.0f * float (i), mid - std::abs (h) - 0.6f);
                p.lineTo (a.getX() + 2.5f + 5.0f * float (i), mid + std::abs (h) + 0.6f);
            }
            break;
        }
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
    g.setFillType (theme::surface (*this, area, look::panel, accent));
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (on ? look::text : look::quiet);
    g.setFont (look::font (15.5f, true));
    g.drawText (title, 16, 10, getWidth() - 60, 22, juce::Justification::centredLeft);
    if (canSwitch())
        paintPower (g, *this, on, accent);
    const auto place = screen();
    const auto shape = glyph (place);
    const juce::Graphics::ScopedSaveState saved (g);
    g.reduceClipRegion (place.expanded (3.0f).toNearestInt());
    if (on)
    {
        theme::glow (g, *this, shape, place, accent, 8.0f);
        g.setFillType (theme::ink (*this, place, accent, 0.13f + 0.2f * std::min (1.0f, energy)));
        g.strokePath (shape, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setFillType (on ? theme::ink (*this, place, accent) : juce::FillType (look::line.brighter (0.25f)));
    g.strokePath (shape, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

Browser::Browser (Processor& p) : owner (p)
{
    search.setFont (look::font (15.0f));
    search.setTextToShowWhenEmpty ("Search", look::quiet);
    search.setIndents (14, 7);
    search.setColour (juce::TextEditor::backgroundColourId, look::panel);
    search.setColour (juce::TextEditor::textColourId, look::text);
    search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    search.setColour (juce::TextEditor::focusedOutlineColourId, look::line.brighter (0.4f));
    search.setTitle ("Search sounds");
    search.onTextChange = [this]
    {
        scroll = 0.0f;
        repaint();
    };
    search.onEscapeKey = [this]
    {
        search.clear();
        search.endTyping();
    };
    search.onReturnKey = [this]
    {
        if (const auto list = rows(); ! list.empty())
            owner.choosePreset (list.front()->name);
        search.endTyping();
    };
    addAndMakeVisible (search);
}

void Browser::resized() { search.setBounds (2, 0, getWidth() - 4, 32); }

void Browser::setCategory (const juce::String& name)
{
    category = name;
    scroll = 0.0f;
    repaint();
}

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
    if (category != "Saved")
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
        if (const auto query = search.getText().trim(); query.isNotEmpty() ? (p.name + " " + p.description + " " + p.category).containsIgnoreCase (query)
                                                                           : category == "Saved" ? owner.isFavorite (p.name) : p.category == category)
            list.push_back (&p);
    return list;
}

juce::StringArray Browser::tabs()
{
    auto names = Processor::families();
    names.addArray ({ "Mine", "Saved" });
    return names;
}

juce::Rectangle<int> Browser::tabCell (int index) const
{
    const int column = index % tabColumns;
    const int left = getWidth() * column / tabColumns;
    return { left, searchHeight + tabHeight * (index / tabColumns), getWidth() * (column + 1) / tabColumns - left, tabHeight };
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
        for (int i = 0; i < tabs().size(); ++i)
            if (tabCell (i).contains (e.getPosition()))
            {
                search.clear();
                setCategory (tabs()[i]);
            }
        return;
    }
    const int row = rowAt (e.getPosition());
    if (row < 0)
        return;
    const auto name = rows()[size_t (row)]->name;
    const bool mine = rows()[size_t (row)]->category == "Mine";
    const bool second = Processor::canBeSecond (*rows()[size_t (row)]);
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem (1, owner.isFavorite (name) ? "Remove from Saved" : "Add to Saved");
        menu.addItem (2, "Blend with the current sound", second && name != owner.presetName());
        if (mine)
            menu.addItem (3, "Move to Trash");
        menu.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<Browser> (this), name] (int choice)
        {
            if (safe == nullptr)
                return;
            if (choice == 1)
                safe->owner.toggleFavorite (name);
            else if (choice == 2)
                safe->owner.choosePartner (name);
            else if (choice == 3)
                safe->owner.deleteSound (name);
            safe->repaint();
        });
    }
    else if (e.x > getWidth() - 40)
    {
        owner.toggleFavorite (name);
        repaint();
    }
    else
    {
        owner.leaveSamplesOnly();
        owner.choosePreset (name);
    }
}

void Browser::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    scroll -= 220.0f * wheel.deltaY;
    clampScroll();
    repaint();
}

void Browser::paint (juce::Graphics& g)
{
    const bool searching = search.getText().trim().isNotEmpty();
    for (int i = 0; i < tabs().size(); ++i)
    {
        const auto cell = tabCell (i).toFloat();
        const bool on = tabs()[i] == category && ! searching;
        g.setColour (on ? look::text : look::quiet);
        g.setFont (look::font (15.0f, on));
        g.drawText (tabs()[i], cell, juce::Justification::centred);
        if (on)
        {
            g.setColour (theme::at (*this, { cell.getCentreX(), cell.getBottom() }, look::accentFor (category)));
            g.fillRoundedRectangle (cell.withTop (cell.getBottom() - 3.0f).withSizeKeepingCentre (26.0f, 2.5f), 1.2f);
        }
    }
    const auto drop = dropArea();
    const auto list = rows();
    {
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (0, tabsHeight, getWidth(), getHeight() - tabsHeight - (drop.isEmpty() ? 0 : 120));
        for (size_t i = 0; i < list.size(); ++i)
        {
            const auto row = juce::Rectangle<float> (0.0f, float (tabsHeight + int (i) * rowHeight) - scroll, float (getWidth()), float (rowHeight));
            const bool chosen = list[i]->name == shown;
            if (chosen || int (i) == hovered)
            {
                g.setFillType (chosen ? theme::ink (*this, row, accent, 0.15f + 0.08f * theme::strength()) : juce::FillType (look::panel));
                g.fillRoundedRectangle (row.reduced (2.0f), 8.0f);
            }
            g.setColour (chosen ? look::text : look::text.withAlpha (0.78f));
            g.setFont (look::font (16.0f, chosen));
            g.drawText (list[i]->name, row.withTrimmedLeft (16.0f).withTrimmedRight (30.0f), juce::Justification::centredLeft);
            const bool saved = owner.isFavorite (list[i]->name);
            if (saved || int (i) == hovered)
            {
                const auto heart = heartShape (juce::Rectangle<float> (13.0f, 12.0f).withCentre ({ row.getRight() - 20.0f, row.getCentreY() }));
                g.setColour (saved ? theme::at (*this, heart.getBounds().getCentre(), look::accentFor (list[i]->category)) : look::quiet);
                saved ? g.fillPath (heart) : g.strokePath (heart, juce::PathStrokeType (1.3f));
            }
        }
    }
    if (list.empty() && drop.isEmpty())
    {
        g.setColour (look::quiet);
        g.setFont (look::font (14.0f));
        g.drawFittedText (searching ? "Nothing matches" : "Tap the heart next to a sound to keep it here", getLocalBounds().withTrimmedTop (tabsHeight + 14).withHeight (44).reduced (18, 0), juce::Justification::centredTop, 2);
    }
    if (drop.isEmpty())
        return;
    juce::Path outline;
    outline.addRoundedRectangle (drop.toFloat(), 10.0f);
    if (dropping)
    {
        g.setFillType (theme::ink (*this, drop.toFloat(), accent, 0.18f));
        g.fillPath (outline);
    }
    juce::Path dashed;
    const float dashes[] { 5.0f, 5.0f };
    juce::PathStrokeType (1.3f).createDashedStroke (dashed, outline, dashes, 2);
    g.setFillType (dropping ? theme::ink (*this, drop.toFloat(), accent) : juce::FillType (look::quiet.withAlpha (0.6f)));
    g.fillPath (dashed);
    g.setColour (look::text);
    g.setFont (look::font (15.0f, true));
    g.drawText (dropping ? "Let go to play it" : "Drop a sound here", drop.withTrimmedBottom (drop.getHeight() / 2 - 2), juce::Justification::centredBottom);
    g.setColour (look::quiet);
    g.setFont (look::font (13.0f));
    g.drawText ("WAV, AIFF, FLAC or MP3", drop.withTrimmedTop (drop.getHeight() / 2 + 4), juce::Justification::centredTop);
}

void TypingField::beginTyping()
{
    setWantsKeyboardFocus (true);
    grabKeyboardFocus();
}

void TypingField::endTyping()
{
    setWantsKeyboardFocus (false);
    giveAwayKeyboardFocus();
}

void TypingField::mouseDown (const juce::MouseEvent& e)
{
    if (! hasKeyboardFocus (true))
        beginTyping();
    juce::TextEditor::mouseDown (e);
}

void TypingField::focusLost (FocusChangeType cause)
{
    setWantsKeyboardFocus (false);
    juce::TextEditor::focusLost (cause);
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

namespace
{
struct ComputerKey
{
    char key;
    int note;
};

constexpr int silentKey = -1;

constexpr std::array<ComputerKey, 45> pianoLayout { {
    { '1', silentKey }, { '2', 61 }, { '3', 63 }, { '4', silentKey }, { '5', 66 }, { '6', 68 }, { '7', 70 }, { '8', silentKey }, { '9', 73 }, { '0', 75 }, { '-', silentKey }, { '=', 78 },
    { 'q', 60 }, { 'w', 62 }, { 'e', 64 }, { 'r', 65 }, { 't', 67 }, { 'y', 69 }, { 'u', 71 }, { 'i', 72 }, { 'o', 74 }, { 'p', 76 }, { '[', 77 }, { ']', 79 },
    { 'a', silentKey }, { 's', 49 }, { 'd', 51 }, { 'f', silentKey }, { 'g', 54 }, { 'h', 56 }, { 'j', 58 }, { 'k', silentKey }, { 'l', 61 }, { ';', 63 }, { '\'', silentKey },
    { 'z', 48 }, { 'x', 50 }, { 'c', 52 }, { 'v', 53 }, { 'b', 55 }, { 'n', 57 }, { 'm', 59 }, { ',', 60 }, { '.', 62 }, { '/', 64 },
} };
}

void Keyboard::playFromComputerKeys()
{
    computerKeys = true;
    setWantsKeyboardFocus (true);
}

void Keyboard::takeComputerKeys()
{
    if (! computerKeys || hasKeyboardFocus (false))
        return;
    const auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const auto* window = getPeer();
    if (dynamic_cast<const juce::TextInputTarget*> (focused) == nullptr && window != nullptr && window->isFocused() && ! isCurrentlyBlockedByAnotherModalComponent())
        grabKeyboardFocus();
}

void Keyboard::followComputerKeys (const std::function<bool (const juce::KeyPress&)>& isDown)
{
    std::array<bool, 128> wanted {};
    for (const auto& [key, note] : pianoLayout)
        if (note != silentKey && isDown (juce::KeyPress (key)))
            wanted[size_t (note)] = true;
    for (int note = 0; note < 128; ++note)
    {
        if (wanted[size_t (note)] == held[size_t (note)])
            continue;
        held[size_t (note)] = wanted[size_t (note)];
        if (wanted[size_t (note)])
            owner.keyboard().noteOn (getMidiChannel(), note, 1.0f);
        else
            owner.keyboard().noteOff (getMidiChannel(), note, 0.0f);
    }
}

bool Keyboard::keyStateChanged (bool)
{
    if (! computerKeys)
        return false;
    const auto before = held;
    followComputerKeys ([] (const juce::KeyPress& key) { return key.isCurrentlyDown(); });
    return held != before;
}

bool Keyboard::keyPressed (const juce::KeyPress& pressed)
{
    return computerKeys && std::any_of (pianoLayout.begin(), pianoLayout.end(), [&pressed] (const ComputerKey& k) { return pressed == juce::KeyPress (k.key); });
}

void Keyboard::focusLost (FocusChangeType cause)
{
    followComputerKeys ([] (const juce::KeyPress&) { return false; });
    juce::MidiKeyboardComponent::focusLost (cause);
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
    const auto colour = on ? theme::at (*this, key.getCentre(), accent) : accent;
    const auto top = on ? colour.withMultipliedBrightness (0.55f) : juce::Colour (over ? 0xff3a343f : 0xff2b262f);
    const auto bottom = on ? colour.brighter (0.35f) : juce::Colour (over ? 0xff504957 : 0xff403946);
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
    const auto colour = on ? theme::at (*this, area.getCentre(), accent) : accent;
    g.setGradientFill (juce::ColourGradient (on ? colour.withMultipliedBrightness (0.4f) : juce::Colour (0xff09070a), 0.0f, area.getY(),
                                             on ? colour : juce::Colour (over ? 0xff2a252e : 0xff171319), 0.0f, area.getBottom(), false));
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

void TextButton::setLabel (const juce::String& text)
{
    if (label != text)
    {
        label = text;
        repaint();
    }
}

void TextButton::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    if (on)
    {
        g.setFillType (theme::ink (*this, area, accent, 0.17f + 0.16f * theme::strength()));
        g.fillRoundedRectangle (area, 0.5f * area.getHeight());
    }
    g.setColour (on || isMouseOver() ? look::text : look::quiet);
    g.setFont (look::font (15.0f, on));
    g.drawText (label, area, juce::Justification::centred);
}

ArrowButton::ArrowButton (bool pointsRight, std::function<void()> a, Shape s) : right (pointsRight), shape (s), action (std::move (a))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (shape == Shape::turn ? (right ? "Redo" : "Undo") : right ? "Next sound" : "Previous sound");
}

void ArrowButton::paint (juce::Graphics& g)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float d = right ? 5.0f : -5.0f;
    juce::Path p;
    if (shape == Shape::turn)
    {
        p.startNewSubPath (c.x - 1.3f * d, c.y + 5.5f);
        p.lineTo (c.x + 0.2f * d, c.y + 5.5f);
        p.cubicTo (c.x + 1.9f * d, c.y + 5.5f, c.x + 1.9f * d, c.y - 2.5f, c.x + 0.2f * d, c.y - 2.5f);
        p.lineTo (c.x - 1.4f * d, c.y - 2.5f);
        p.startNewSubPath (c.x - 0.6f * d, c.y - 6.0f);
        p.lineTo (c.x - 1.4f * d, c.y - 2.5f);
        p.lineTo (c.x - 0.6f * d, c.y + 1.0f);
        p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, c.x, c.y));
        g.setColour (isMouseOver() ? look::text : look::quiet);
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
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
    g.setFillType (theme::ink (*this, bar, accent));
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * level), 2.0f);
    g.setColour (look::text);
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ bar.getX() + 6.0f + parameter.getValue() * (bar.getWidth() - 12.0f), bar.getCentreY() }));
}

ChoiceButton::ChoiceButton (Processor& p, const juce::String& id, int count, const juce::String& text) : parameter (find (p, id)), choices (count), prefix (text)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (parameter.getName (40));
    refresh();
}

void ChoiceButton::refresh()
{
    auto now = extraName != nullptr ? extraName() : juce::String();
    if (now.isEmpty())
        now = parameter.getCurrentValueAsText();
    if (now != shown)
    {
        shown = now;
        repaint();
    }
}

void ChoiceButton::paint (juce::Graphics& g)
{
    const bool off = whenOff.isNotEmpty() && parameter.getValue() <= 0.0f;
    paintMenuButton (g, *this, off ? whenOff : prefix + shown, off, accent);
}

void ChoiceButton::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    const bool elsewhere = extraName != nullptr && extraName().isNotEmpty();
    const int current = elsewhere ? -1 : juce::roundToInt (parameter.convertFrom0to1 (parameter.getValue()));
    for (int i = 0; i < choices; ++i)
        if (listed == nullptr || listed (i) || i == current)
            menu.addItem (i + 1, parameter.getText (parameter.convertTo0to1 (float (i)), 40), allowed == nullptr || allowed (i), i == current);
    if (addExtras != nullptr)
        addExtras (menu);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()), [safe = juce::Component::SafePointer<ChoiceButton> (this)] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;
        if (safe->chooseExtra != nullptr)
            safe->chooseExtra (choice >= firstExtra ? choice - firstExtra : -1);
        if (choice < firstExtra)
            setWithGesture (safe->parameter, float (choice - 1));
        safe->refresh();
    });
}

void MenuButton::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void MenuButton::setText (const juce::String& now, bool isQuiet)
{
    if (text != now || quiet != isQuiet)
    {
        text = now;
        quiet = isQuiet;
        repaint();
    }
}

void MenuButton::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    fill (menu);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()), [safe = juce::Component::SafePointer<MenuButton> (this)] (int choice)
    {
        if (safe != nullptr && choice != 0)
            safe->chosen (choice);
    });
}

SwitchButton::SwitchButton (Processor& p, const juce::String& id, const juce::String& text) : parameter (find (p, id)), label (text)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTitle (parameter.getName (40));
    refresh();
}

void SwitchButton::refresh()
{
    if (const bool now = parameter.getValue() > 0.5f; now != on)
    {
        on = now;
        repaint();
    }
}

void SwitchButton::mouseDown (const juce::MouseEvent&)
{
    setWithGesture (parameter, on ? 0.0f : 1.0f);
    refresh();
}

void SwitchButton::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setFillType (on ? theme::ink (*this, area, accent, 0.24f + 0.1f * theme::strength()) : juce::FillType (juce::Colour (isMouseOver() ? 0xff2f2935 : 0xff231e28)));
    g.fillRoundedRectangle (area, 6.0f);
    if (on)
    {
        g.setFillType (theme::ink (*this, area, accent, 0.7f));
        g.drawRoundedRectangle (area, 6.0f, 1.2f);
    }
    g.setColour (on ? look::text : look::quiet);
    g.setFont (look::font (13.5f, on));
    g.drawText (label, area, juce::Justification::centred);
}

SourceChip::SourceChip (Processor& p, ekaterina::Source s) : owner (p), source (s)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setTitle (sourceName (s) + ", drag onto a knob");
}

void SourceChip::follow (juce::Colour c)
{
    bool now = false;
    for (int i = 1; i <= ekaterina::routeCount && ! now; ++i)
        now = juce::roundToInt (owner.knob ("mod" + juce::String (i) + "Source")) == int (source) && owner.knob ("mod" + juce::String (i) + "Target") > 0.5f;
    const int wave = juce::roundToInt (owner.knob ("lfo" + juce::String (lfo() + 1) + "Shape"));
    auto drawing = owner.wave (lfo());
    if (drawing.base != wave)
        drawing = {};
    const double cycles = owner.shownCycles (lfo());
    const float at = now ? float (cycles - std::floor (cycles)) : 0.0f;
    const float next = now ? owner.shownSource (source) : 0.0f;
    if (now == used && wave == shape && drawing == drawn && std::abs (at - place) < 0.015f && std::abs (next - level) < 0.02f && c == accent)
        return;
    used = now;
    shape = wave;
    drawn = std::move (drawing);
    place = at;
    level = next;
    accent = c;
    repaint();
}

void SourceChip::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (isMouseOver() ? 0xff2a2430 : 0xff18151b));
    g.fillRoundedRectangle (area, 0.5f * area.getHeight());
    const auto icon = area.withTrimmedLeft (15.0f).withWidth (34.0f).withSizeKeepingCentre (34.0f, 12.0f);
    const bool random = shape == 4 || shape == 5;
    juce::Path line;
    for (int i = 0; i <= 60; ++i)
    {
        const float t = float (i) / 60.0f;
        const juce::Point<float> at { icon.getX() + t * icon.getWidth(), icon.getCentreY() - 0.5f * icon.getHeight() * (drawn.isEmpty() ? ekaterina::lfoValue (shape, (random ? 3.0 : 0.0) + std::min (0.9999, double (t)) * (random ? 4.0 : 1.0), 77u) : drawn.valueAt (t)) };
        i == 0 ? line.startNewSubPath (at) : line.lineTo (at);
    }
    g.setColour (used ? theme::at (*this, icon.getCentre(), accent) : isMouseOver() ? look::text : look::quiet);
    g.strokePath (line, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (used)
    {
        g.setColour (look::text);
        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ icon.getX() + place * icon.getWidth(), icon.getCentreY() - 0.5f * icon.getHeight() * level }));
    }
    g.setColour (used || isMouseOver() ? look::text : look::quiet);
    g.setFont (look::font (13.5f, used));
    g.drawText (sourceName (source), area.withTrimmedLeft (58.0f), juce::Justification::centredLeft);
}

void SourceChip::mouseDrag (const juce::MouseEvent&)
{
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this); container != nullptr && ! container->isDragAndDropActive())
        container->startDragging (int (source), this, juce::ScaledImage (createComponentSnapshot (getLocalBounds(), true, 2.0f), 2.0));
}

Strip::Strip (const juce::String& text, bool springsBack, std::function<void (float)> a) : label (text), springs (springsBack), action (std::move (a)) { setTitle (text); }

void Strip::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void Strip::move (const juce::MouseEvent& e)
{
    const float place = 1.0f - juce::jlimit (0.0f, 1.0f, (float (e.y) - 6.0f) / std::max (1.0f, float (getHeight()) - 30.0f));
    value = springs ? 2.0f * place - 1.0f : place;
    action (value);
    repaint();
}

void Strip::mouseUp (const juce::MouseEvent&)
{
    if (! springs)
        return;
    value = 0.0f;
    action (0.0f);
    repaint();
}

void Strip::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (look::quiet);
    g.setFont (look::font (11.5f));
    g.drawText (label, area.removeFromBottom (17.0f), juce::Justification::centred);
    const auto slot = area.reduced (3.0f, 1.0f);
    g.setColour (juce::Colour (0xff1d1921));
    g.fillRoundedRectangle (slot, 6.0f);
    const float place = springs ? 0.5f + 0.5f * value : value;
    const float y = slot.getBottom() - 6.0f - place * (slot.getHeight() - 12.0f);
    const float base = springs ? slot.getCentreY() : slot.getBottom() - 6.0f;
    g.setFillType (theme::ink (*this, slot, accent, 0.35f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (slot.getX() + 5.0f, std::min (y, base), slot.getRight() - 5.0f, std::max (y, base)));
    g.setColour (theme::at (*this, { slot.getCentreX(), y }, accent));
    g.fillRoundedRectangle (slot.getX() + 3.0f, y - 2.0f, slot.getWidth() - 6.0f, 4.0f, 2.0f);
}
