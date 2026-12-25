#include "Samples.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int gap = 12;
constexpr int rowHeight = 46;
constexpr int headingHeight = 34;

juce::String keyName (int midi) { return juce::MidiMessage::getMidiNoteName (midi, true, true, 5); }

int setting (const Processor& p, const char* id) { return juce::roundToInt (p.knob (id)); }

class ShapePanel final : public Panel
{
public:
    explicit ShapePanel (Processor& p) : Panel (p, "Voice")
    {
        for (const auto& [id, label] : std::initializer_list<std::pair<const char*, const char*>> { { "vocalFormant", "Formant" }, { "vocalTune", "Tune" }, { "vocalSpeed", "Speed" }, { "vocalDouble", "Double" },
                                                                                                  { "vocalAttack", "Attack" }, { "vocalRelease", "Release" }, { "vocalLevel", "Level" } })
            addKnob (id, label);
        addSwitch ("vocalTape", "Tape pitch");
        addSwitch ("vocalWhole", "Play whole");
        addSwitch ("vocalFit", "Fit to tempo");
    }
    void resized() override
    {
        for (int i = 0; i < int (switches.size()); ++i)
            switches[size_t (i)]->setBounds (16, 38 + 28 * i, 104, 25);
        placeKnobs (getLocalBounds().withTrimmedTop (18).withTrimmedBottom (12).withTrimmedLeft (134).withTrimmedRight (8));
    }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        const bool tape = owner.knob ("vocalTape") > 0.5f;
        knobs[0]->setDimmed (tape);
        knobs[1]->setDimmed (tape);
        switches[1]->setVisible (setting (owner, "vocalMode") < 2);
    }
};
}

void VoiceBrowser::arrange()
{
    rows.clear();
    juce::String kind;
    int top = 0;
    for (const auto& v : owner.voiceList())
    {
        if (v.kind != kind)
        {
            kind = v.kind;
            rows.push_back ({ kind, {}, true, false, top, headingHeight });
            top += headingHeight;
        }
        rows.push_back ({ v.name, v.description, false, v.kind == "Mine", top, rowHeight });
        top += rowHeight;
    }
    scroll = juce::jlimit (0.0f, float (std::max (0, top - listHeight())), scroll);
}

void VoiceBrowser::refresh()
{
    const auto now = owner.voiceName();
    if (version != owner.voiceListVersion())
    {
        version = owner.voiceListVersion();
        arrange();
        repaint();
    }
    if (now != shown)
    {
        shown = now;
        for (const auto& row : rows)
            if (! row.heading && row.text == now)
                scroll = juce::jlimit (float (std::max (0, row.top + row.height - listHeight())), float (std::max (0, row.top - headingHeight)), scroll);
        repaint();
    }
}

void VoiceBrowser::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
}

void VoiceBrowser::setDropping (bool on)
{
    if (dropping != on)
    {
        dropping = on;
        repaint();
    }
}

int VoiceBrowser::rowAt (juce::Point<int> at) const
{
    if (at.y >= listHeight())
        return -1;
    for (size_t i = 0; i < rows.size(); ++i)
        if (const float y = float (at.y) + scroll; ! rows[i].heading && y >= float (rows[i].top) && y < float (rows[i].top + rows[i].height))
            return int (i);
    return -1;
}

void VoiceBrowser::mouseMove (const juce::MouseEvent& e)
{
    if (const int row = rowAt (e.getPosition()); row != hovered)
    {
        hovered = row;
        setMouseCursor (row >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void VoiceBrowser::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void VoiceBrowser::mouseDown (const juce::MouseEvent& e)
{
    const int row = rowAt (e.getPosition());
    if (row < 0)
        return;
    const auto name = rows[size_t (row)].text;
    if (! e.mods.isPopupMenu())
    {
        owner.chooseVoice (name);
        return;
    }
    if (! rows[size_t (row)].mine)
        return;
    juce::PopupMenu menu;
    menu.addItem (1, "Move to Trash");
    menu.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<VoiceBrowser> (this), name] (int choice)
    {
        if (safe != nullptr && choice == 1)
            safe->owner.deleteVoice (name);
    });
}

void VoiceBrowser::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const int total = rows.empty() ? 0 : rows.back().top + rows.back().height;
    scroll = juce::jlimit (0.0f, float (std::max (0, total - listHeight())), scroll - 260.0f * wheel.deltaY);
    repaint();
}

void VoiceBrowser::paint (juce::Graphics& g)
{
    {
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (0, 0, getWidth(), listHeight());
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto area = juce::Rectangle<float> (0.0f, float (rows[i].top) - scroll, float (getWidth()), float (rows[i].height));
            if (rows[i].heading)
            {
                g.setColour (theme::at (*this, area.getBottomLeft().translated (40.0f, 0.0f), accent));
                g.setFont (look::font (13.0f, true));
                g.drawText (rows[i].text, area.withTrimmedLeft (14.0f).withTrimmedBottom (5.0f), juce::Justification::bottomLeft);
                continue;
            }
            const bool chosen = rows[i].text == shown;
            if (chosen || int (i) == hovered)
            {
                g.setFillType (chosen ? theme::ink (*this, area, accent, 0.15f + 0.08f * theme::strength()) : juce::FillType (look::panel));
                g.fillRoundedRectangle (area.reduced (2.0f), 8.0f);
            }
            auto text = area.withTrimmedLeft (16.0f).withTrimmedRight (10.0f).reduced (0.0f, 5.0f);
            g.setColour (chosen ? look::text : look::text.withAlpha (0.8f));
            g.setFont (look::font (15.5f, chosen));
            g.drawText (rows[i].text, text.removeFromTop (19.0f), juce::Justification::centredLeft);
            g.setColour (look::quiet);
            g.setFont (look::font (12.0f));
            g.drawText (rows[i].detail, text, juce::Justification::centredLeft);
        }
    }
    const auto drop = getLocalBounds().removeFromBottom (dropHeight).reduced (2, 4).toFloat();
    juce::Path outline;
    outline.addRoundedRectangle (drop, 10.0f);
    if (dropping)
    {
        g.setFillType (theme::ink (*this, drop, accent, 0.18f));
        g.fillPath (outline);
    }
    juce::Path dashed;
    const float dashes[] { 5.0f, 5.0f };
    juce::PathStrokeType (1.3f).createDashedStroke (dashed, outline, dashes, 2);
    g.setFillType (dropping ? theme::ink (*this, drop, accent) : juce::FillType (look::quiet.withAlpha (0.7f)));
    g.fillPath (dashed);
    g.setColour (look::text);
    g.setFont (look::font (14.5f, true));
    g.drawText ("Drop your own acapella", drop.withTrimmedTop (16.0f).removeFromTop (22.0f), juce::Justification::centred);
    g.setColour (look::quiet);
    g.setFont (look::font (12.5f));
    g.drawFittedText ("It gets cut, tuned and spread over the keys", drop.withTrimmedTop (40.0f).reduced (14.0f, 0.0f).toNearestInt(), juce::Justification::centredTop, 2, 1.0f);
}

WavePanel::WavePanel (Processor& p)
    : Panel (p, {}),
      before (false, [this] { turnBank (-1); }),
      after (true, [this] { turnBank (1); }),
      cutting ("Cut by phrase", [this] { owner.cutVoice (name, ! byPhrase); })
{
    before.setTitle ("Earlier cuts");
    after.setTitle ("Later cuts");
    addChildComponent (before);
    addChildComponent (after);
    addChildComponent (cutting);
}

int WavePanel::banks() const { return kit == nullptr ? 0 : (int (kit->slices.size()) + ekaterina::bankSize - 1) / ekaterina::bankSize; }

void WavePanel::turnBank (int direction)
{
    if (const int next = bank() + direction; next >= 0 && next < banks())
        setWithGesture (knobParameter (owner, "vocalSlice"), float (next * ekaterina::bankSize));
}

void WavePanel::resized()
{
    before.setBounds (getWidth() - 84, 12, 34, 34);
    after.setBounds (getWidth() - 48, 12, 34, 34);
    cutting.setBounds (getWidth() - 220, 14, 128, 30);
    arrange();
}

void WavePanel::arrange()
{
    tiles.clear();
    hovered = -1;
    if (kit == nullptr || getWidth() < 100)
        return;
    const int first = bank() * ekaterina::bankSize;
    const int last = std::min (int (kit->slices.size()), first + ekaterina::bankSize);
    if (kit->spoken)
    {
        arrangePhrases (first, last);
        return;
    }
    const auto area = getLocalBounds().toFloat().withTrimmedTop (76.0f).withTrimmedBottom (14.0f).reduced (14.0f, 0.0f);
    double total = 0.0;
    std::vector<double> shares;
    for (int i = first; i < last; ++i)
        total += shares.emplace_back (std::sqrt (std::min (8.0, double (kit->slices[size_t (i)].end - kit->slices[size_t (i)].start) / kit->rate) + 0.05));
    constexpr float space = 4.0f;
    const float usable = area.getWidth() - space * float (last - first - 1);
    const float narrowest = std::min (38.0f, usable / float (std::max (1, last - first)));
    const float spare = usable - narrowest * float (last - first);
    float x = area.getX();
    for (int i = first; i < last; ++i)
    {
        const auto& s = kit->slices[size_t (i)];
        const float width = narrowest + spare * float (shares[size_t (i - first)] / total);
        Tile tile;
        tile.slice = i;
        tile.area = { x, area.getY(), width, area.getHeight() };
        tile.name = juce::String (s.name);
        tile.key = mode == 1 ? keyName (ekaterina::VocalPlayer::firstPad + i - first) : s.root < 0.0f ? juce::String ("no pitch") : s.melody ? juce::String ("line") : keyName (juce::roundToInt (s.root));
        const auto body = tile.area.withTrimmedTop (24.0f).withTrimmedBottom (24.0f).reduced (4.0f, 0.0f);
        const int points = std::max (4, int (body.getWidth() / 2.0f));
        const float* audio = kit->audio.data() + ekaterina::VocalKit::padding;
        std::vector<float> tops;
        for (int k = 0; k < points; ++k)
        {
            const int from = s.start + int (double (s.end - s.start) * k / points);
            const int to = std::max (from + 1, s.start + int (double (s.end - s.start) * (k + 1) / points));
            float top = 0.0f;
            for (int n = from; n < to; ++n)
                top = std::max (top, std::abs (audio[n]));
            tops.push_back (top);
        }
        const float highest = std::max (1.0e-6f, *std::max_element (tops.begin(), tops.end()));
        for (int k = 0; k < points; ++k)
        {
            const float high = std::max (1.2f, body.getHeight() * tops[size_t (k)] / highest);
            tile.wave.addRoundedRectangle (body.getX() + float (k) * body.getWidth() / float (points), body.getCentreY() - 0.5f * high, 1.3f, high, 0.6f);
        }
        tiles.push_back (std::move (tile));
        x += width + space;
    }
}

void WavePanel::arrangePhrases (int first, int last)
{
    const auto area = getLocalBounds().toFloat().withTrimmedTop (72.0f).withTrimmedBottom (10.0f).reduced (14.0f, 0.0f);
    constexpr float space = 4.0f;
    const int lines = std::max (5, (last - first + 1) / 2);
    const float width = 0.5f * (area.getWidth() - space);
    const float height = area.getHeight() / float (lines);
    for (int i = first; i < last; ++i)
    {
        const auto& s = kit->slices[size_t (i)];
        const int at = i - first;
        Tile tile;
        tile.slice = i;
        tile.area = { area.getX() + float (at / lines) * (width + space), area.getY() + float (at % lines) * height, width, height - space };
        tile.name = juce::String::fromUTF8 (s.name.c_str());
        if (mode == 1)
            tile.key = keyName (ekaterina::VocalPlayer::firstPad + at);
        tiles.push_back (std::move (tile));
    }
}

int WavePanel::tileAt (juce::Point<float> at) const
{
    for (size_t i = 0; i < tiles.size(); ++i)
        if (tiles[i].area.contains (at))
            return int (i);
    return -1;
}

void WavePanel::advance (float seconds)
{
    Panel::advance (seconds);
    const auto now = owner.voiceKit();
    const int total = now != nullptr ? int (now->slices.size()) : 0;
    const int slice = juce::jlimit (0, std::max (0, total - 1), setting (owner, "vocalSlice"));
    const int nowMode = setting (owner, "vocalMode");
    const auto nowName = owner.voiceName();
    const bool renewed = now != kit;
    if (renewed || slice / ekaterina::bankSize != bank() || nowMode != mode)
    {
        kit = now;
        chosen = slice;
        mode = nowMode;
        arrange();
        repaint();
    }
    if (renewed || nowName != name || version != owner.voiceListVersion())
    {
        name = nowName;
        version = owner.voiceListVersion();
        description.clear();
        bool mine = false;
        for (const auto& v : owner.voiceList())
            if (v.name == name)
            {
                description = v.description;
                mine = v.kind == "Mine";
            }
        byPhrase = mine && owner.voiceIsCutByPhrase (name);
        cutting.setLabel (byPhrase ? "Cut by note" : "Cut by phrase");
        cutting.setVisible (mine);
        repaint();
    }
    before.setVisible (banks() > 1);
    after.setVisible (banks() > 1);
    const int sounding = owner.samplesMode() > 0 || owner.slicePlaying() >= 0 ? owner.slicePlaying() : -1;
    const float at = owner.slicePlace();
    const auto told = owner.notice();
    const auto wrong = owner.voiceTrouble();
    if (slice != chosen || sounding != playing || (sounding >= 0 && std::abs (at - place) > 0.5f) || told != notice || wrong != trouble)
    {
        chosen = slice;
        playing = sounding;
        place = at;
        notice = told;
        trouble = wrong;
        repaint();
    }
}

void WavePanel::mouseMove (const juce::MouseEvent& e)
{
    const int now = tileAt (e.position);
    if (now != hovered)
    {
        hovered = now;
        setMouseCursor (now >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void WavePanel::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void WavePanel::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    if (const int tile = tileAt (e.position); tile >= 0)
        owner.playSlice (tiles[size_t (tile)].slice);
}

void WavePanel::mouseDrag (const juce::MouseEvent& e)
{
    const int tile = tileAt (e.mouseDownPosition);
    if (dragging || kit == nullptr || ! kit->spoken || tile < 0 || e.getDistanceFromDragStart() < 6)
        return;
    dragging = true;
    juce::String error;
    const auto file = owner.bouncePhrase (tiles[size_t (tile)].slice, error);
    if (file == juce::File())
        owner.showNotice (error);
    else
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void WavePanel::paintPhrase (juce::Graphics& g, const Tile& tile, bool under) const
{
    const bool on = tile.slice == chosen;
    const bool sounds = tile.slice == playing;
    const auto& s = kit->slices[size_t (tile.slice)];
    g.setFillType (on ? theme::ink (*this, tile.area, accent, 0.2f + 0.1f * theme::strength()) : juce::FillType (juce::Colour (under ? 0xff2a2430 : 0xff1e1a22)));
    g.fillRoundedRectangle (tile.area, 6.0f);
    if (sounds)
    {
        const float along = juce::jlimit (0.0f, 1.0f, (place - float (s.start)) / float (std::max (1, s.end - s.start)));
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (tile.area.withWidth (along * tile.area.getWidth()).getSmallestIntegerContainer());
        g.setFillType (theme::ink (*this, tile.area, accent, 0.35f));
        g.fillRoundedRectangle (tile.area, 6.0f);
    }
    auto text = tile.area.reduced (10.0f, 0.0f);
    g.setColour (theme::at (*this, tile.area.getCentre(), accent));
    g.setFont (look::font (12.0f, true));
    g.drawText (tile.key, text.removeFromLeft (34.0f), juce::Justification::centredLeft);
    g.setColour (look::quiet);
    g.setFont (look::font (12.0f));
    g.drawText (juce::String (double (s.end - s.start) / kit->rate, 1) + " s", text.removeFromRight (36.0f), juce::Justification::centredRight);
    g.setColour (on || sounds || under ? look::text : look::text.withAlpha (0.82f));
    g.setFont (look::font (13.0f));
    g.drawFittedText (tile.name, text.toNearestInt(), juce::Justification::centredLeft, 2, 0.85f);
}

void WavePanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    g.setColour (look::text);
    g.setFont (look::title (24.0f));
    g.drawText (name, 18, 10, 420, 32, juce::Justification::centredLeft);
    g.setColour (notice.isNotEmpty() ? look::text : look::quiet);
    g.setFont (look::font (13.5f));
    const auto count = kit != nullptr && kit->spoken ? juce::String ("Click a phrase to hear it, drag it to your song.") : kit != nullptr ? juce::String (kit->slices.size()) + (kit->slices.size() == 1 ? " cut" : " cuts") + (banks() > 1 ? ", bank " + juce::String (bank() + 1) + " of " + juce::String (banks()) : juce::String()) : trouble.isNotEmpty() ? trouble : juce::String ("Loading");
    g.drawText (notice.isNotEmpty() ? notice : description + (description.isNotEmpty() ? ".  " : "") + count, 18, 42, getWidth() - 40, 22, juce::Justification::centredLeft);
    for (size_t i = 0; i < tiles.size(); ++i)
    {
        const auto& tile = tiles[i];
        if (kit != nullptr && kit->spoken)
        {
            paintPhrase (g, tile, int (i) == hovered);
            continue;
        }
        const bool on = tile.slice == chosen;
        const bool sounds = tile.slice == playing;
        g.setFillType (on ? theme::ink (*this, tile.area, accent, 0.2f + 0.1f * theme::strength()) : juce::FillType (juce::Colour (int (i) == hovered ? 0xff2a2430 : 0xff1e1a22)));
        g.fillRoundedRectangle (tile.area, 7.0f);
        g.setFillType (sounds ? juce::FillType (look::text) : theme::ink (*this, tile.area, accent, on ? 1.0f : 0.62f));
        g.fillPath (tile.wave);
        if (sounds && kit != nullptr)
        {
            const auto& s = kit->slices[size_t (tile.slice)];
            const float along = juce::jlimit (0.0f, 1.0f, (place - float (s.start)) / float (std::max (1, s.end - s.start)));
            g.setColour (theme::at (*this, tile.area.getCentre(), accent));
            g.fillRect (tile.area.getX() + 4.0f + along * (tile.area.getWidth() - 8.0f), tile.area.getY() + 24.0f, 1.6f, tile.area.getHeight() - 48.0f);
        }
        g.setColour (on || sounds ? look::text : look::quiet);
        g.setFont (look::font (12.0f, on));
        g.drawFittedText (tile.name, tile.area.withHeight (24.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        g.drawFittedText (tile.key, tile.area.withTop (tile.area.getBottom() - 24.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
}

void ModePanel::Roll::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    const float press = isMouseButtonDown() ? 0.85f : isMouseOver() ? 1.08f : 1.0f;
    g.setFillType (theme::ink (*this, area, accent, 1.0f, [press] (juce::Colour c) { return c.withMultipliedBrightness (press); }));
    g.fillRoundedRectangle (area, 0.5f * area.getHeight());
    g.setColour (look::background);
    g.setFont (look::font (16.0f, true));
    g.drawText ("New chop", area, juce::Justification::centred);
}

void ModePanel::Roll::mouseUp (const juce::MouseEvent& e)
{
    repaint();
    if (contains (e.getPosition()))
        action();
}

void ModePanel::Handle::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (isMouseOver() ? 0xff332c3a : 0xff231e28));
    g.fillRoundedRectangle (area, 0.5f * area.getHeight());
    g.setFillType (theme::ink (*this, area, accent, 0.8f));
    g.drawRoundedRectangle (area, 0.5f * area.getHeight(), 1.2f);
    g.setColour (look::text);
    g.setFont (look::font (14.0f));
    g.drawText ("Drag to your song", area, juce::Justification::centred);
}

void ModePanel::Handle::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6)
        return;
    dragging = true;
    juce::String error;
    const auto file = owner.bounceChop (error);
    if (file == juce::File())
        owner.showNotice (error);
    else
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void ModePanel::Handle::mouseUp (const juce::MouseEvent& e)
{
    const bool dragged = std::exchange (dragging, false);
    if (dragged || ! contains (e.getPosition()))
        return;
    juce::String error;
    const auto file = owner.bounceChop (error);
    owner.showNotice (file == juce::File() ? error : "Saved " + file.getFileName());
    if (file != juce::File())
        file.revealToUser();
}

ModePanel::ModePanel (Processor& p) : Panel (p, {}), modes (p, "vocalMode", 3), handle (p)
{
    addAndMakeVisible (modes);
    addChildComponent (roll);
    addChildComponent (handle);
    addKnob ("vocalDensity", "Busy");
    addKnob ("vocalSwing", "Swing");
    addChoice ("vocalKey", 12);
    addChoice ("vocalScale", 3);
    roll.setTitle ("New chop");
    roll.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    roll.action = [this]
    {
        auto& seed = knobParameter (owner, "vocalSeed");
        const int old = juce::roundToInt (seed.convertFrom0to1 (seed.getValue()));
        int next = old;
        while (next == old)
            next = 1 + juce::Random::getSystemRandom().nextInt (9999);
        setWithGesture (seed, float (next));
    };
}

void ModePanel::setTint (juce::Colour c)
{
    modes.setAccent (c);
    for (auto* now : { &roll.accent, &handle.accent })
        if (*now != c)
        {
            *now = c;
            repaint();
        }
}

juce::Rectangle<float> ModePanel::grid() const { return getLocalBounds().toFloat().withTrimmedTop (58.0f).withTrimmedBottom (14.0f).withTrimmedLeft (16.0f).withTrimmedRight (366.0f); }

void ModePanel::resized()
{
    modes.setBounds (14, 12, 252, 34);
    choices[1]->setBounds (282, 14, 100, 30);
    choices[0]->setBounds (388, 14, 66, 30);
    roll.setBounds (getWidth() - 168, 22, 152, 42);
    handle.setBounds (getWidth() - 168, 78, 152, 36);
    knobs[0]->setBounds (getWidth() - 348, 22, 84, 100);
    knobs[1]->setBounds (getWidth() - 262, 22, 84, 100);
}

void ModePanel::advance (float seconds)
{
    Panel::advance (seconds);
    modes.refresh();
    const int now = setting (owner, "vocalMode");
    const auto spoken = owner.voiceKit();
    if (const bool talks = spoken != nullptr && spoken->spoken; now != mode || talks != speech)
    {
        mode = now;
        speech = talks;
        roll.setVisible (mode == 2);
        handle.setVisible (mode == 2);
        for (auto& knob : knobs)
            knob->setVisible (mode == 2);
        for (auto& choice : choices)
            choice->setVisible (mode > 0 && ! speech);
        repaint();
    }
    choices[0]->setVisible (mode > 0 && ! speech && setting (owner, "vocalScale") < 2);
    if (mode != 2)
        return;
    const auto latest = owner.voiceKit();
    const std::array<float, 5> asked { float (setting (owner, "vocalSlice") / ekaterina::bankSize), owner.knob ("vocalSeed"), owner.knob ("vocalDensity"), owner.knob ("vocalKey"), owner.knob ("vocalScale") };
    if (latest != kit || asked != patternFor)
    {
        kit = latest;
        patternFor = asked;
        pattern = kit != nullptr ? ekaterina::makeChop (*kit, int (asked[0]), int (asked[1]), asked[2], int (asked[3]), int (asked[4])) : ekaterina::ChopPattern();
        repaint();
    }
    if (const float at = owner.chopStep(); std::abs (at - step) > 0.01f)
    {
        step = at;
        repaint (grid().expanded (4.0f).toNearestInt());
    }
}

void ModePanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    if (mode < 2)
    {
        const auto area = getLocalBounds().withTrimmedTop (56).withTrimmedBottom (12).reduced (18, 0);
        g.setColour (look::text);
        g.setFont (look::font (15.0f));
        g.drawText (speech ? (mode == 0 ? "The chosen phrase on every key. C5 plays it as it was recorded, the rest higher or lower." : "Every key plays a different phrase, starting at C5.") : mode == 0 ? "The chosen cut sings every key you play. Hold a key and long notes keep going." : "Every key plays a different cut, starting at C5. The name of its key is under each cut.", area.withHeight (24), juce::Justification::centredLeft);
        g.setColour (look::quiet);
        g.setFont (look::font (13.5f));
        g.drawText (speech ? "Fit to tempo makes each phrase last whole half bars of your song. Play whole lets it finish when you lift the key." : mode == 0 ? "Whole lines play as they were sung on C5." : "Choose Minor or Major and the key of your song, and every cut moves to its nearest note.", area.withTrimmedTop (26).withHeight (22), juce::Justification::centredLeft);
        return;
    }
    const auto area = grid();
    const float width = area.getWidth() / float (ekaterina::chopSteps);
    for (int i = 0; i < ekaterina::chopSteps; ++i)
    {
        g.setColour (juce::Colour (i / 4 % 2 == 0 ? 0xff221d27 : 0xff1b171f));
        g.fillRect (area.getX() + float (i) * width, area.getY(), width - 1.0f, area.getHeight());
    }
    if (pattern.count == 0)
        return;
    float low = 200.0f;
    float high = 0.0f;
    for (int i = 0; i < pattern.count; ++i)
    {
        low = std::min (low, pattern.steps[size_t (i)].note);
        high = std::max (high, pattern.steps[size_t (i)].note);
    }
    const float span = std::max (6.0f, high - low);
    for (int i = 0; i < pattern.count; ++i)
    {
        const auto& s = pattern.steps[size_t (i)];
        const float up = (s.note - 0.5f * (low + high)) / span + 0.5f;
        const auto cell = juce::Rectangle<float> (area.getX() + float (s.start) * width, area.getY() + (1.0f - up) * (area.getHeight() - 12.0f), std::max (width * 0.6f, float (s.length) * width - 1.5f), 12.0f);
        const bool sounds = step >= float (s.start) && step < float (s.start) + s.length;
        g.setColour (sounds ? look::text : theme::at (*this, cell.getCentre(), accent).withAlpha (0.45f + 0.5f * s.level));
        g.fillRoundedRectangle (cell, 3.0f);
    }
    if (step >= 0.0f)
    {
        g.setColour (look::text.withAlpha (0.7f));
        g.fillRect (area.getX() + step * width, area.getY() - 2.0f, 1.4f, area.getHeight() + 4.0f);
    }
}

SamplesPage::SamplesPage (Processor& p) : heard (p, "vocalOn", 3), wave (add<WavePanel> (p)), mode (add<ModePanel> (p))
{
    add<ShapePanel> (p);
    addAndMakeVisible (heard);
}

void SamplesPage::resized()
{
    auto area = getLocalBounds();
    heard.setBounds (area.removeFromTop (36).removeFromLeft (290));
    area.removeFromTop (gap);
    panels[2]->setBounds (area.removeFromBottom (128));
    area.removeFromBottom (gap);
    panels[1]->setBounds (area.removeFromBottom (134));
    area.removeFromBottom (gap);
    panels[0]->setBounds (area);
}

void SamplesPage::tick (float seconds, juce::Colour c)
{
    setAccent (c);
    mode.setTint (c);
    heard.setAccent (c);
    heard.refresh();
    advance (seconds);
}

void SamplesPage::paint (juce::Graphics& g)
{
    g.setColour (look::quiet);
    g.setFont (look::font (13.5f));
    g.drawText ("What the keys play. Echo, Reverb, Pump and the rest of the effects work on the voice too.", 306, 0, getWidth() - 306, 36, juce::Justification::centredLeft);
}
