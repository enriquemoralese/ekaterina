#include "LfoEditor.h"

#include <cmath>

namespace
{
constexpr int randomCycles = 8;
constexpr float reach = 11.0f;
constexpr float trail = 0.26f;
const juce::Colour button { 0xff231e28 };
const juce::Colour buttonOver { 0xff2f2935 };

juce::Colour withAlpha (juce::Colour c, float alpha) { return c.withAlpha (juce::jlimit (0.0f, 1.0f, alpha)); }
}

WaveGraph::WaveGraph (Processor& p) : owner (p)
{
    setTitle ("LFO wave");
    show (0);
}

WaveGraph::~WaveGraph() { release(); }

/** Ends a drag, keeping what it drew. */
void WaveGraph::release()
{
    const bool changed = std::exchange (moved, false) && held.kind != Spot::Kind::none;
    held = {};
    if (changed)
        owner.finishWave();
}

int WaveGraph::chosenShape() const { return juce::roundToInt (owner.knob ("lfo" + juce::String (lfo + 1) + "Shape")); }

void WaveGraph::show (int which)
{
    release();
    lfo = which;
    hovered = {};
    cycles = owner.shownCycles (lfo);
    follow();
}

float WaveGraph::valueAt (double c) const
{
    return isRandom() ? ekaterina::lfoValue (shape, c, seed) : drawing.valueAt (float (c - std::floor (c)));
}

void WaveGraph::follow()
{
    if (held.kind != Spot::Kind::none && (chosenShape() != shape || owner.wave (lfo) != kept))
    {
        held = {};
        moved = false;
    }
    if (held.kind == Spot::Kind::none)
    {
        const int now = chosenShape();
        auto wave = owner.wave (lfo);
        if (wave.isEmpty() || wave.base != now)
            wave = ekaterina::Drawing::of (now);
        if (now != shape || wave != drawing)
        {
            shape = now;
            drawing = std::move (wave);
            hovered = {};
        }
    }
    seed = owner.shownSeed (lfo);
    const double target = owner.shownCycles (lfo);
    cycles = std::abs (target - cycles) > 0.5 ? target : cycles + 0.4 * (target - cycles);
    repaint();
}

juce::String WaveGraph::hint() const
{
    if (! inside)
        return {};
    return isRandom() ? "Random: it never repeats, so it cannot be drawn" : "Double-click adds a point. Drag the rings to bend the line.";
}

bool WaveGraph::bends (size_t i) const
{
    const auto& a = drawing.points[i];
    const auto& b = drawing.points[i + 1];
    return b.x - a.x > 0.055f && std::abs (a.y - b.y) > 0.02f;
}

juce::Point<float> WaveGraph::middle (size_t i) const
{
    const auto& a = drawing.points[i];
    const auto& b = drawing.points[i + 1];
    return { xOf (0.5f * (a.x + b.x)), yOf (a.y + (b.y - a.y) * ekaterina::Drawing::bent (0.5f, a.bend)) };
}

WaveGraph::Spot WaveGraph::find (juce::Point<float> at) const
{
    Spot best;
    if (isRandom())
        return best;
    float nearest = reach;
    for (size_t i = 0; i < drawing.points.size(); ++i)
        if (const float d = at.getDistanceFrom ({ xOf (drawing.points[i].x), yOf (drawing.points[i].y) }); d < nearest)
        {
            nearest = d;
            best = { Spot::Kind::point, i };
        }
    if (best.kind == Spot::Kind::none)
        for (size_t i = 0; i + 1 < drawing.points.size(); ++i)
            if (bends (i))
                if (const float d = at.getDistanceFrom (middle (i)); d < nearest)
                {
                    nearest = d;
                    best = { Spot::Kind::bend, i };
                }
    return best;
}

void WaveGraph::point (Spot spot)
{
    hovered = spot;
    setMouseCursor (spot.kind == Spot::Kind::none ? juce::MouseCursor::NormalCursor : spot.kind == Spot::Kind::bend ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::UpDownLeftRightResizeCursor);
}

void WaveGraph::mouseMove (const juce::MouseEvent& e)
{
    inside = true;
    point (find (e.position));
}

void WaveGraph::mouseExit (const juce::MouseEvent&)
{
    inside = false;
    if (held.kind == Spot::Kind::none)
        hovered = {};
}

void WaveGraph::mouseDown (const juce::MouseEvent& e)
{
    held = e.mods.isPopupMenu() ? Spot {} : find (e.position);
    moved = false;
    if (held.kind == Spot::Kind::none)
        return;
    point (held);
    kept = owner.wave (lfo);
    heldBend = drawing.points[held.index].bend;
    heldFrom = e.position.y;
}

void WaveGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (held.kind != Spot::Kind::none && (chosenShape() != shape || owner.wave (lfo) != kept))
        follow();
    if (held.kind == Spot::Kind::none || (! moved && e.getDistanceFromDragStart() < 2))
        return;
    auto& p = drawing.points[held.index];
    if (held.kind == Spot::Kind::bend)
    {
        const float up = drawing.points[held.index + 1].y > p.y ? 1.0f : -1.0f;
        p.bend = juce::jlimit (-1.0f, 1.0f, heldBend + up * (heldFrom - e.position.y) / 55.0f);
    }
    else
    {
        float x = (e.position.x - 8.0f) / (float (getWidth()) - 16.0f);
        float y = juce::jlimit (-1.0f, 1.0f, (0.5f * float (getHeight()) - e.position.y) / (0.5f * float (getHeight()) - 9.0f));
        if (! e.mods.isShiftDown() && ! e.mods.isAltDown())
        {
            const float lineX = std::round (16.0f * x) / 16.0f;
            const float lineY = std::round (4.0f * y) / 4.0f;
            x = std::abs (xOf (lineX) - xOf (x)) < 5.0f ? lineX : x;
            y = std::abs (yOf (lineY) - yOf (y)) < 5.0f ? lineY : y;
        }
        if (held.index > 0 && held.index + 1 < drawing.points.size())
            p.x = juce::jlimit (drawing.points[held.index - 1].x, drawing.points[held.index + 1].x, x);
        p.y = y;
    }
    moved = true;
    publish();
}

void WaveGraph::publish()
{
    drawing.base = shape;
    kept = drawing == ekaterina::Drawing::of (shape) ? ekaterina::Drawing() : drawing;
    owner.setWave (lfo, kept);
    repaint();
}

void WaveGraph::mouseUp (const juce::MouseEvent& e)
{
    release();
    point (find (e.position));
}

void WaveGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    held = {};
    if (isRandom() || e.mods.isPopupMenu() || e.getNumberOfClicks() % 2 != 0)
        return;
    const auto spot = find (e.position);
    auto& points = drawing.points;
    if (spot.kind == Spot::Kind::point)
    {
        if (spot.index == 0 || spot.index + 1 == points.size())
            return;
        points.erase (points.begin() + std::ptrdiff_t (spot.index));
    }
    else
    {
        if (points.size() >= size_t (ekaterina::Drawing::largest))
        {
            owner.showNotice ("A wave holds up to " + juce::String (ekaterina::Drawing::largest) + " points");
            return;
        }
        const float x = juce::jlimit (0.001f, 0.999f, (e.position.x - 8.0f) / (float (getWidth()) - 16.0f));
        const float y = juce::jlimit (-1.0f, 1.0f, (0.5f * float (getHeight()) - e.position.y) / (0.5f * float (getHeight()) - 9.0f));
        const auto after = std::find_if (points.begin(), points.end(), [x] (const auto& p) { return p.x > x; });
        points.insert (after, { x, y, std::prev (after)->bend });
    }
    publish();
    owner.finishWave();
    point (find (e.position));
}

void WaveGraph::paint (juce::Graphics& g)
{
    const float left = xOf (0.0f);
    const float right = xOf (1.0f);
    const float top = yOf (1.0f);
    const float base = yOf (-1.0f);
    for (int i = 0; i <= 8; ++i)
    {
        g.setColour (i % 4 == 0 ? look::line : look::line.withAlpha (0.55f));
        g.fillRect (xOf (float (i) / 8.0f) - 0.5f, top, 1.0f, base - top);
    }
    for (int i = 0; i <= 4; ++i)
    {
        g.setColour (i % 2 == 0 ? look::line : look::line.withAlpha (0.55f));
        g.fillRect (left, yOf (0.5f * float (i) - 1.0f) - 0.5f, right - left, 1.0f);
    }

    const double span = isRandom() ? double (randomCycles) : 1.0;
    const double start = std::floor (cycles / span) * span;
    const float now = float ((cycles - start) / span);
    const auto height = [&] (float u) { return valueAt (start + double (juce::jlimit (0.0f, 0.99999f, u)) * span); };
    std::vector<float> places;
    constexpr int samples = 306;
    for (int i = 0; i <= samples; ++i)
        places.push_back (float (i) / float (samples));
    if (! isRandom())
        for (const auto& p : drawing.points)
        {
            places.push_back (std::max (0.0f, p.x - 1.0e-5f));
            places.push_back (p.x);
        }
    std::sort (places.begin(), places.end());
    juce::Path curve;
    curve.startNewSubPath (left, yOf (height (0.0f)));
    for (const float u : places)
        curve.lineTo (xOf (u), yOf (height (u)));
    auto body = curve;
    body.lineTo (right, base);
    body.lineTo (left, base);
    body.closeSubPath();

    const float light = theme::strength();
    const auto ink = [&] (float from, float to, float first, float last)
    {
        constexpr int stops = 18;
        const auto colour = [&] (float t)
        {
            const float u = from + (to - from) * t;
            const float seen = u - std::floor (u);
            return withAlpha (theme::at (*this, { xOf (u), yOf (height (seen)) }, accent), first + (last - first) * t);
        };
        juce::ColourGradient gradient (colour (0.0f), xOf (from), 0.0f, colour (1.0f), xOf (to), 0.0f, false);
        for (int i = 1; i < stops; ++i)
            gradient.addColour (double (i) / stops, colour (float (i) / float (stops)));
        return gradient;
    };
    g.setGradientFill (ink (0.0f, 1.0f, 0.11f + 0.05f * light, 0.11f + 0.05f * light));
    g.fillPath (body);
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (body);
        for (int turn = 0; turn < (isRandom() ? 1 : 2); ++turn)
        {
            const float end = now + float (turn);
            const auto area = juce::Rectangle<float>::leftTopRightBottom (std::max (left, xOf (end - trail)), top, std::min (right, xOf (end)), base);
            if (area.getWidth() > 0.0f && area.getRight() > area.getX())
            {
                g.setGradientFill (ink (end - trail, end, 0.0f, 0.3f + 0.1f * light));
                g.fillRect (area);
            }
        }
    }
    const auto stroke = [&] (float width, float alpha)
    {
        g.setGradientFill (ink (0.0f, 1.0f, alpha, alpha));
        g.strokePath (curve, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    if (light > 0.01f)
        for (const auto& [width, alpha] : std::initializer_list<std::pair<float, float>> { { 13.0f, 0.05f }, { 8.5f, 0.08f }, { 5.0f, 0.15f } })
            stroke (width, alpha * light);
    stroke (1.7f + 0.3f * light, 1.0f);

    const juce::Point<float> head (xOf (now), yOf (height (now)));
    g.setColour (look::text.withAlpha (0.18f));
    g.fillRect (head.x - 0.5f, top, 1.0f, base - top);
    const auto dot = [&g] (juce::Point<float> at, float radius) { g.fillEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (at)); };
    const auto ring = [&g] (juce::Point<float> at, float radius, float width) { g.drawEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (at), width); };
    if (! isRandom())
    {
        for (size_t i = 0; i + 1 < drawing.points.size(); ++i)
            if (bends (i))
            {
                const auto at = middle (i);
                const bool warm = hovered == Spot { Spot::Kind::bend, i };
                g.setColour (look::panel);
                dot (at, warm ? 4.0f : 3.0f);
                g.setColour (warm ? look::text : theme::at (*this, at, accent));
                ring (at, warm ? 4.0f : 3.0f, 1.4f);
            }
        g.setColour (look::text);
        for (size_t i = 0; i < drawing.points.size(); ++i)
            dot ({ xOf (drawing.points[i].x), yOf (drawing.points[i].y) }, hovered == Spot { Spot::Kind::point, i } ? 4.4f : 3.2f);
    }
    g.setColour (theme::at (*this, head, accent));
    dot (head, 5.0f);
    g.setColour (look::text);
    ring (head, 5.0f, 1.8f);

    if (held.kind == Spot::Kind::point && moved)
    {
        const auto& p = drawing.points[held.index];
        const auto text = juce::String (juce::roundToInt (100.0f * p.x)) + " %   " + (p.y > 0.0f ? "+" : "") + juce::String (juce::roundToInt (100.0f * p.y)) + " %";
        const auto box = juce::Rectangle<float> (88.0f, 20.0f).withPosition (juce::jlimit (left, right - 88.0f, xOf (p.x) + 9.0f), juce::jlimit (top, base - 20.0f, yOf (p.y) - 26.0f));
        g.setColour (juce::Colour (0xff332c39));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (look::text);
        g.setFont (look::font (13.0f));
        g.drawText (text, box, juce::Justification::centred);
    }
}

LfoPanel::Tab::Tab (const juce::String& text, std::function<void()> a) : label (text), action (std::move (a))
{
    setTitle (text);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void LfoPanel::Tab::set (bool shouldBeOn, juce::Colour c)
{
    if (on == shouldBeOn && accent == c)
        return;
    on = shouldBeOn;
    accent = c;
    repaint();
}

void LfoPanel::Tab::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour (on || isMouseOver() ? look::text : look::quiet);
    g.setFont (look::font (15.5f, on));
    g.drawText (label, area, juce::Justification::centred);
    if (on)
    {
        const auto line = juce::Rectangle<float> (26.0f, 2.5f).withCentre ({ area.getCentreX(), area.getBottom() - 2.5f });
        g.setFillType (theme::ink (*this, line, accent));
        g.fillRoundedRectangle (line, 1.2f);
    }
}

LfoPanel::ShapeButton::ShapeButton (int s, const juce::String& name, std::function<void()> a) : shape (s), action (std::move (a))
{
    setTitle (name);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void LfoPanel::ShapeButton::set (bool shouldBeOn, juce::Colour c)
{
    if (on == shouldBeOn && accent == c)
        return;
    on = shouldBeOn;
    accent = c;
    repaint();
}

void LfoPanel::ShapeButton::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setFillType (on ? theme::ink (*this, area, accent, 0.24f + 0.1f * theme::strength()) : juce::FillType (isMouseOver() ? buttonOver : button));
    g.fillRoundedRectangle (area, 6.0f);
    if (on)
    {
        g.setFillType (theme::ink (*this, area, accent, 0.7f));
        g.drawRoundedRectangle (area, 6.0f, 1.2f);
    }
    const auto icon = juce::Rectangle<float> (20.0f, 9.6f).withCentre (area.getCentre());
    const bool random = shape >= ekaterina::Drawing::shapes;
    const double span = random ? 5.0 : 1.0;
    juce::Path line;
    for (int i = 0; i <= 104; ++i)
    {
        const float t = float (i) / 104.0f;
        const juce::Point<float> at { icon.getX() + t * icon.getWidth(), icon.getCentreY() - 0.5f * icon.getHeight() * ekaterina::lfoValue (shape, (random ? 3.0 : 0.0) + std::min (0.9999, double (t)) * span, 77u) };
        i == 0 ? line.startNewSubPath (at) : line.lineTo (at);
    }
    g.setColour (on ? theme::at (*this, area.getCentre(), accent) : isMouseOver() ? look::text : look::quiet);
    g.strokePath (line, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

LfoPanel::LfoPanel (Processor& p) : Panel (p, {}), graph (p)
{
    addAndMakeVisible (graph);
    const juce::StringArray names { "Sine", "Triangle", "Saw", "Square", "Steps", "Drift" };
    for (int i = 0; i < 2; ++i)
    {
        tabs[size_t (i)] = std::make_unique<Tab> ("LFO " + juce::String (i + 1), [this, i] { show (i); });
        addAndMakeVisible (*tabs[size_t (i)]);
        addKnob (id (i, "Rate"), "Rate");
        addKnob (id (i, "Beats"), "Rate").countInBeats();
        addKnob (id (i, "Fade"), "Fade in");
        addSwitch (id (i, "Sync"), "Sync");
        addSwitch (id (i, "Trigger"), "Restart");
    }
    for (int i = 0; i < int (shapes.size()); ++i)
    {
        shapes[size_t (i)] = std::make_unique<ShapeButton> (i, names[i], [this, i] { choose (i); });
        addAndMakeVisible (*shapes[size_t (i)]);
    }
    show (0);
}

void LfoPanel::show (int lfo)
{
    shown = lfo;
    graph.show (lfo);
    advance (0.0f);
}

void LfoPanel::choose (int shape)
{
    owner.setWave (shown, {});
    setWithGesture (knobParameter (owner, id (shown, "Shape")), float (shape));
    advance (0.0f);
}

void LfoPanel::resized()
{
    for (int i = 0; i < 2; ++i)
    {
        tabs[size_t (i)]->setBounds (12 + i * 58, 8, 52, 30);
        const int middle = 40 + (getHeight() - 46 - 108) / 2;
        knobs[size_t (3 * i)]->setBounds (662, middle, 84, 108);
        knobs[size_t (3 * i + 1)]->setBounds (662, middle, 84, 108);
        knobs[size_t (3 * i + 2)]->setBounds (752, middle, 84, 108);
        switches[size_t (2 * i)]->setBounds (700, 9, 56, 26);
        switches[size_t (2 * i + 1)]->setBounds (762, 9, 72, 26);
    }
    for (int i = 0; i < int (shapes.size()); ++i)
        shapes[size_t (i)]->setBounds (372 + i * 44, 9, 38, 26);
    graph.setBounds (10, 40, 628, getHeight() - 46);
}

void LfoPanel::advance (float seconds)
{
    Panel::advance (seconds);
    for (int i = 0; i < 2; ++i)
    {
        const bool here = i == shown;
        const bool sync = owner.knob (id (i, "Sync")) > 0.5f;
        tabs[size_t (i)]->set (here, accent);
        knobs[size_t (3 * i)]->setVisible (here && ! sync);
        knobs[size_t (3 * i + 1)]->setVisible (here && sync);
        knobs[size_t (3 * i + 2)]->setVisible (here);
        switches[size_t (2 * i)]->setVisible (here);
        switches[size_t (2 * i + 1)]->setVisible (here);
    }
    graph.setAccent (accent);
    graph.follow();
    const int shape = juce::roundToInt (owner.knob (id (shown, "Shape")));
    const auto wave = owner.wave (shown);
    const bool drawn = ! wave.isEmpty() && wave.base == shape;
    for (int i = 0; i < int (shapes.size()); ++i)
        shapes[size_t (i)]->set (i == shape && ! drawn, accent);
    if (const auto now = graph.hint(); now != hint)
    {
        hint = now;
        repaint (130, 0, 240, 40);
    }
}

void LfoPanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    g.setColour (look::quiet);
    g.setFont (look::font (11.5f));
    g.drawFittedText (hint, 134, 8, 228, 28, juce::Justification::centredLeft, 2, 1.0f);
}
