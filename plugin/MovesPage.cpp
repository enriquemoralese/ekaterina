#include "MovesPage.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr int headerHeight = 42;
constexpr int gap = 12;
constexpr float rulerHeight = 20.0f;
constexpr float side = 10.0f;
constexpr float gripReach = 9.0f;

juce::String idOf (ekaterina::MoveKind kind, ekaterina::Move move) { return ekaterina::moveDescriptions[2 * size_t (kind) + size_t (move)].id; }
juce::String wayName (bool clears) { return clears ? "Clears up" : "Comes in"; }
}

MoveGraph::MoveGraph (Processor& p, ekaterina::MoveKind k) : owner (p), kind (k)
{
    setTitle (k == ekaterina::MoveKind::underwater ? "Underwater bars" : "Full Reverb bars");
    follow();
}

MoveGraph::~MoveGraph() { release(); }

juce::Rectangle<float> MoveGraph::screen() const { return getLocalBounds().toFloat().reduced (side, 0.0f).withTrimmedTop (rulerHeight); }

float MoveGraph::xOf (double bar) const
{
    const auto area = screen();
    return area.getX() + float (bar - first) / float (barsShown) * area.getWidth();
}

double MoveGraph::barAt (float x) const
{
    const auto area = screen();
    return first + double (x - area.getX()) / double (area.getWidth()) * barsShown;
}

void MoveGraph::setLit (bool isLit)
{
    if (std::exchange (lit, isLit) != isLit)
        repaint();
}

void MoveGraph::showFrom (int bar)
{
    const int wanted = juce::jlimit (0, ekaterina::lastSongBar - barsShown, bar);
    if (std::exchange (first, wanted) != wanted)
        repaint();
}

void MoveGraph::follow()
{
    if (held.section < 0)
        if (const auto now = owner.moveLane (kind); now != lane)
        {
            lane = now;
            chosen = lane.empty() ? -1 : juce::jlimit (0, int (lane.size()) - 1, chosen);
            repaint();
        }
    if (const double now = owner.songBar(); std::abs (now - songBar) > 0.02)
    {
        for (const double bar : { songBar, now })
            repaint (juce::Rectangle<float> (4.0f, float (getHeight())).withCentre ({ xOf (bar), 0.5f * float (getHeight()) }).getSmallestIntegerContainer());
        songBar = now;
    }
}

MoveGraph::Spot MoveGraph::find (juce::Point<float> at) const
{
    Spot best;
    float nearest = gripReach;
    for (int i = 0; i < int (lane.size()); ++i)
    {
        const auto& one = lane[size_t (i)];
        const float from = xOf (one.from);
        const float to = xOf (one.to);
        if (at.x > from + (to - from) / 3.0f && at.x < to - (to - from) / 3.0f)
            return { i, Grip::body };
        for (const auto& [x, grip] : { std::pair { from, Grip::start }, std::pair { to, Grip::end } })
            if (const float away = std::abs (at.x - x); away < nearest || (away <= nearest && i == chosen && best.grip != Grip::none))
            {
                nearest = away;
                best = { i, grip };
            }
        if (best.grip == Grip::none && at.x >= from && at.x < to)
            best = { i, Grip::body };
    }
    return best;
}

void MoveGraph::store() { owner.setMoveLane (kind, lane); }

void MoveGraph::release()
{
    held = {};
    if (std::exchange (changed, false))
        owner.finishWave();
}

void MoveGraph::add (int bar)
{
    if (bar < 0 || bar >= ekaterina::lastSongBar || lane.size() >= ekaterina::mostSections)
        return;
    int from = 0;
    int to = ekaterina::lastSongBar;
    for (const auto& one : lane)
    {
        if (bar >= one.from && bar < one.to)
        {
            chosen = int (&one - lane.data());
            return;
        }
        if (one.to <= bar)
            from = std::max (from, one.to);
        if (one.from > bar)
            to = std::min (to, one.from);
    }
    from = std::max (from, bar - bar % 4);
    const ekaterina::MoveSection one { from, std::min (to, from + usualBars), true };
    lane.push_back (one);
    lane = ekaterina::tidy (lane);
    chosen = int (std::find (lane.begin(), lane.end(), one) - lane.begin());
    if (onAdd)
        onAdd();
    store();
    changed = true;
}

void MoveGraph::remove (int section)
{
    if (section < 0 || section >= int (lane.size()))
        return;
    lane.erase (lane.begin() + section);
    chosen = lane.empty() ? -1 : std::min (section, int (lane.size()) - 1);
    store();
    changed = true;
    release();
    repaint();
}

void MoveGraph::turn (bool clears)
{
    if (chosen < 0 || lane[size_t (chosen)].clears == clears)
        return;
    lane[size_t (chosen)].clears = clears;
    store();
    owner.finishWave();
    repaint();
}

void MoveGraph::mouseMove (const juce::MouseEvent& e)
{
    const auto spot = find (e.position);
    setMouseCursor (spot.grip == Grip::none ? juce::MouseCursor::PointingHandCursor : spot.grip == Grip::body ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void MoveGraph::mouseDown (const juce::MouseEvent& e)
{
    release();
    follow();
    if (e.getNumberOfClicks() > 2 || (! e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu()))
        return;
    const auto spot = find (e.position);
    if (e.mods.isPopupMenu())
    {
        if (e.getNumberOfClicks() == 1)
            remove (spot.section);
        return;
    }
    fresh = spot.section < 0 || (fresh && e.getNumberOfClicks() > 1);
    if (spot.section < 0)
        add (juce::jlimit (first, first + barsShown - 1, int (std::floor (barAt (e.position.x)))));
    else
    {
        chosen = spot.section;
        held = spot;
        before = lane;
        grabbed = barAt (e.position.x);
    }
    repaint();
}

void MoveGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (held.section < 0 || held.section >= int (before.size()) || ! e.mouseWasDraggedSinceMouseDown())
        return;
    const auto at = size_t (held.section);
    const int low = at > 0 ? before[at - 1].to : 0;
    const int high = at + 1 < before.size() ? before[at + 1].from : ekaterina::lastSongBar;
    const int step = int (std::lround (barAt (e.position.x) - grabbed));
    auto one = before[at];
    if (held.grip == Grip::start)
        one.from = juce::jlimit (low, one.to - 1, one.from + step);
    else if (held.grip == Grip::end)
        one.to = juce::jlimit (one.from + 1, high, one.to + step);
    else
    {
        const int moved = juce::jlimit (low - one.from, high - one.to, step);
        one.from += moved;
        one.to += moved;
    }
    if (one == lane[at])
        return;
    lane[at] = one;
    changed = true;
    store();
    repaint();
}

void MoveGraph::mouseUp (const juce::MouseEvent&) { release(); }

void MoveGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    follow();
    if (e.getNumberOfClicks() == 2 && ! e.mods.isPopupMenu() && ! std::exchange (fresh, false))
        remove (find (e.position).section);
}

void MoveGraph::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (held.section >= 0)
        return;
    const float turn = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : -w.deltaY;
    wheel += 4.0f * turn;
    const int pages = int (wheel);
    wheel -= float (pages);
    if (pages != 0 && onScroll)
        onScroll (first + pages * page);
}

void MoveGraph::paint (juce::Graphics& g)
{
    const auto area = screen();
    g.setColour (look::background.withAlpha (0.55f));
    g.fillRoundedRectangle (area, 6.0f);
    g.setFont (look::font (11.0f));
    for (int bar = first; bar < first + barsShown; bar += 4)
    {
        const bool strong = bar % 8 == 0;
        const float x = xOf (bar);
        g.setColour (look::line.withAlpha (strong ? 1.0f : 0.45f));
        if (bar > first)
            g.fillRect (x - 0.5f, area.getY(), 1.0f, area.getHeight());
        g.setColour (look::quiet.withAlpha (0.8f));
        if (strong)
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (36.0f, 15.0f).withCentre ({ x, 8.0f }).translated (bar == first ? 18.0f : 0.0f, 0.0f), bar == first ? juce::Justification::centredLeft : juce::Justification::centred);
    }
    if (lane.empty())
    {
        g.setColour (look::quiet);
        g.setFont (look::font (14.0f));
        g.drawText ("Click the bar where it begins, like 1 for the intro.", area, juce::Justification::centred);
    }

    const float high = area.getY() + 34.0f;
    const float low = area.getBottom() - 12.0f;
    const auto ink = [&] (juce::Rectangle<float> box, float alpha) { return lit ? theme::ink (*this, box, accent, alpha) : juce::FillType (look::quiet.withAlpha (0.7f * alpha)); };
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (area.getSmallestIntegerContainer());
        for (int i = 0; i < int (lane.size()); ++i)
        {
            const auto& one = lane[size_t (i)];
            const bool isChosen = i == chosen;
            const auto box = juce::Rectangle<float>::leftTopRightBottom (xOf (one.from), area.getY(), xOf (one.to), area.getBottom());
            g.setFillType (ink (box, isChosen ? 0.1f : 0.05f));
            g.fillRect (box);
            juce::Path curve;
            for (int k = 0; k <= 48; ++k)
            {
                const float t = float (k) / 48.0f;
                const juce::Point<float> at { box.getX() + t * box.getWidth(), low + (high - low) * ekaterina::moveShape (double (t), one.clears) };
                k == 0 ? curve.startNewSubPath (at) : curve.lineTo (at);
            }
            auto under = curve;
            under.lineTo (box.getBottomRight());
            under.lineTo (box.getBottomLeft());
            under.closeSubPath();
            g.setFillType (ink (box, isChosen ? 0.3f : 0.16f));
            g.fillPath (under);
            g.setFillType (ink (box, isChosen ? 1.0f : 0.55f));
            g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto bars = juce::String (one.from + 1) + " to " + juce::String (one.to + 1);
            g.setColour (isChosen ? look::text : look::quiet);
            g.setFont (look::font (12.0f, isChosen));
            g.drawText (box.getWidth() > 84.0f ? "Bars " + bars : bars, box.withHeight (24.0f).withTrimmedLeft (7.0f).withTrimmedRight (2.0f), juce::Justification::centredLeft, false);
        }
    }
    if (songBar >= first && songBar < first + barsShown)
    {
        g.setColour (look::text.withAlpha (0.75f));
        g.fillRect (xOf (songBar) - 0.5f, area.getY(), 1.0f, area.getHeight());
    }
    if (chosen >= 0)
    {
        const auto& one = lane[size_t (chosen)];
        for (const bool start : { true, false })
        {
            const int bar = start ? one.from : one.to;
            if (bar < first || bar > first + barsShown)
                continue;
            const juce::Point<float> at { xOf (bar), start == one.clears ? high : low };
            g.setColour (look::panel);
            g.fillEllipse (juce::Rectangle<float> (17.0f, 17.0f).withCentre (at));
            g.setColour (lit ? look::text : look::quiet);
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (at));
        }
    }
}

MovePanel::MovePanel (Processor& p, ekaterina::MoveKind kind, const juce::String& name, const juce::String& words)
    : Panel (p, name),
      what (words),
      power (knobParameter (p, idOf (kind, ekaterina::Move::underwaterOn))),
      bars (p, kind)
{
    addAndMakeVisible (bars);
    addChildComponent (way);
    addKnob (idOf (kind, ekaterina::Move::underwaterDepth), "Depth");
    way.setTitle (name + " way");
    way.fill = [this] (juce::PopupMenu& menu)
    {
        const bool clears = bars.chosenClears();
        menu.addItem (1, wayName (true), true, clears);
        menu.addItem (2, wayName (false), true, ! clears);
    };
    way.chosen = [this] (int id)
    {
        bars.turn (id == 1);
        advance (0.0f);
    };
    bars.onAdd = [this]
    {
        if (power.getValue() < 0.5f)
            setWithGesture (power, 1.0f);
    };
}

void MovePanel::resized()
{
    bars.setBounds (8, headerHeight + 8, getWidth() - 8 - 126, getHeight() - headerHeight - 8 - 20);
    way.setBounds (getWidth() - 150, 9, 104, 25);
    knobs[0]->setBounds (getWidth() - 112, 112, 92, 104);
}

void MovePanel::advance (float seconds)
{
    Panel::advance (seconds);
    bars.setAccent (accent);
    way.setAccent (accent);
    bars.follow();
    const bool isOn = power.getValue() > 0.5f;
    bars.setLit (isOn);
    knobs[0]->setDimmed (! isOn || bars.chosenSection() < 0);
    way.setVisible (bars.chosenSection() >= 0);
    way.setText (wayName (bars.chosenClears()), ! isOn);
    if (std::exchange (wasOn, isOn) != isOn)
        repaint();
}

void MovePanel::mouseMove (const juce::MouseEvent& e) { setMouseCursor (e.y < headerHeight ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }

void MovePanel::mouseUp (const juce::MouseEvent& e)
{
    if (e.getMouseDownY() < headerHeight)
        setWithGesture (power, power.getValue() > 0.5f ? 0.0f : 1.0f);
    advance (0.0f);
}

void MovePanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    paintPower (g, *this, power.getValue() > 0.5f, accent);
    g.setColour (look::quiet);
    g.setFont (look::font (12.5f));
    g.drawText (what + " Song bars, as in the playlist. Plays once.", 112, 10, getWidth() - 280, 22, juce::Justification::centredLeft);
    g.setFont (look::font (12.0f));
    g.drawText ("Click an empty bar to add. Drag the ends or the middle. Double-click removes. Scroll for later bars.", 18, getHeight() - 20, getWidth() - 150, 16, juce::Justification::centredLeft);
}

MovesPage::MovesPage (Processor& p)
{
    auto& water = add<MovePanel> (p, ekaterina::MoveKind::underwater, "Underwater", "Takes the highs away.").graph();
    auto& wash = add<MovePanel> (p, ekaterina::MoveKind::fullReverb, "Full Reverb", "Opens the reverb of the sound.").graph();
    water.onScroll = wash.onScroll = [&water, &wash] (int bar)
    {
        water.showFrom (bar);
        wash.showFrom (bar);
    };
}

void MovesPage::resized()
{
    auto area = getLocalBounds();
    panels[0]->setBounds (area.removeFromTop ((getHeight() - gap) / 2));
    panels[1]->setBounds (area.withTrimmedTop (gap));
}
