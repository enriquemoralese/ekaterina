#include "Pages.h"

#include "LfoEditor.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr int gap = 12;
constexpr int titleHeight = 36;

class LayersPanel final : public Panel
{
public:
    explicit LayersPanel (Processor& p) : Panel (p, "Layers")
    {
        const std::array<std::pair<const char*, const char*>, ekaterina::layerCount> all { { { "layerSample", "Recording" }, { "layerHalo", "Halo" }, { "layerGlass", "Glass" }, { "layerAir", "Breath" },
                                                                         { "layerPad", "Pad" }, { "layerShimmer", "Shimmer" }, { "layerFm", "FM" }, { "layerSynth", "Synth" } } };
        for (const auto& [id, label] : all)
            addKnob (id, label);
    }
    void resized() override
    {
        auto row = getLocalBounds().reduced (12, 0).withTrimmedBottom (14).removeFromBottom (112);
        const int width = std::min (206, row.getWidth() / std::max (1, int (std::count (present.begin(), present.end(), true))));
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            knobs[i]->setVisible (present[i]);
            if (present[i])
                knobs[i]->setBounds (row.removeFromLeft (width).withSizeKeepingCentre (std::min (width, 104), row.getHeight()));
        }
    }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        std::array<bool, ekaterina::layerCount> now {};
        for (size_t i = 0; i < now.size(); ++i)
            now[i] = owner.hasLayer (i);
        if (now != present)
        {
            present = now;
            resized();
        }
    }
    void paint (juce::Graphics& g) override
    {
        Panel::paint (g);
        g.setColour (look::quiet);
        g.setFont (look::font (13.0f));
        g.drawText ("What this sound is made of.", getLocalBounds().withTrimmedLeft (84).withTrimmedRight (16).removeFromTop (titleHeight + 5), juce::Justification::centredLeft);
    }

private:
    std::array<bool, ekaterina::layerCount> present {};
};

class FilterPanel final : public Panel
{
public:
    explicit FilterPanel (Processor& p) : Panel (p, "Filter")
    {
        addKnob ("filterCutoff", "Cutoff");
        addKnob ("filterReso", "Resonance");
        addChoice ("filterMode", 4);
    }
    void resized() override
    {
        choices[0]->setBounds (getWidth() - 102, 9, 88, 26);
        placeKnobs (getLocalBounds().withTrimmedBottom (12).removeFromBottom (100).removeFromRight (190).withTrimmedRight (8));
    }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        const int mode = juce::roundToInt (owner.knob ("filterMode"));
        const auto live = [this] (const char* id) { const auto i = ekaterina::indexOf (id); return ekaterina::moved (ekaterina::parameterDescriptions[i], owner.knob (id), owner.shownOffset (i)); };
        const float cutoff = live ("filterCutoff");
        const float reso = live ("filterReso");
        for (auto& knob : knobs)
            knob->setDimmed (mode == 0);
        if (mode != shownMode || std::abs (cutoff - shownCutoff) > 0.002f * cutoff || std::abs (reso - shownReso) > 0.002f)
        {
            shownMode = mode;
            shownCutoff = cutoff;
            shownReso = reso;
            repaint();
        }
    }
    void paint (juce::Graphics& g) override
    {
        Panel::paint (g);
        const auto area = getLocalBounds().toFloat().withTrimmedTop (48.0f).withTrimmedBottom (18.0f).withTrimmedLeft (18.0f).withTrimmedRight (214.0f);
        juce::Path curve;
        const double q = 0.6 * std::pow (18.0, double (shownReso));
        for (int i = 0; i <= 120; ++i)
        {
            const double t = i / 120.0;
            const double x = 30.0 * std::pow (600.0, t) / shownCutoff;
            const double first = 1.0 / std::sqrt (std::pow (1.0 - x * x, 2.0) + x * x / (q * q));
            const double second = 1.0 / std::sqrt (std::pow (1.0 - x * x, 2.0) + x * x / 0.36);
            const double gain = shownMode == 1 ? first * second : shownMode == 2 ? 1.4 * x * first : shownMode == 3 ? x * x * first * x * x * second : 1.0;
            const float y = juce::jlimit (0.0f, 1.0f, float ((20.0 * std::log10 (gain + 1.0e-6) + 36.0) / 60.0));
            const juce::Point<float> at { area.getX() + float (t) * area.getWidth(), area.getBottom() - y * area.getHeight() };
            i == 0 ? curve.startNewSubPath (at) : curve.lineTo (at);
        }
        if (shownMode > 0)
            theme::glow (g, *this, curve, area, accent, 8.0f);
        g.setFillType (shownMode == 0 ? juce::FillType (look::line.brighter (0.3f)) : theme::ink (*this, area, accent));
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
        if (shownMode > 0)
        {
            curve.lineTo (area.getBottomRight());
            curve.lineTo (area.getBottomLeft());
            curve.closeSubPath();
            g.setFillType (theme::ink (*this, area, accent, 0.12f + 0.08f * theme::strength()));
            g.fillPath (curve);
        }
    }

private:
    int shownMode = -1;
    float shownCutoff = 1000.0f;
    float shownReso = 0.0f;
};

class StudioPanel final : public Panel
{
public:
    explicit StudioPanel (Processor& p) : Panel (p, "Studio")
    {
        addKnob ("studio", "Amount");
        addChoice ("studioSource", int (ekaterina::studioInstruments.size()));
    }
    void resized() override
    {
        choices[0]->setBounds (getWidth() - 122, 9, 108, 26);
        placeKnobs (getLocalBounds().withTrimmedBottom (12).removeFromBottom (100).removeFromRight (110).withTrimmedRight (8));
    }
    void paint (juce::Graphics& g) override
    {
        Panel::paint (g);
        const juce::StringArray lines { "A steel tine and its magnetic pickup", "A steel reed and its electric pickup", "Wooden pipes with moving air", "Sixteen bowed players in a section", "Fourteen singers, between ooh and ahh" };
        const int which = juce::jlimit (0, lines.size() - 1, juce::roundToInt (owner.knob ("studioSource")));
        g.setColour (look::text.withAlpha (0.85f));
        g.setFont (look::font (14.5f));
        const auto area = getLocalBounds().withTrimmedLeft (18).withTrimmedRight (124).withTrimmedTop (52);
        g.drawFittedText (lines[which], area.withHeight (40), juce::Justification::topLeft, 2, 1.0f);
        g.setColour (look::quiet);
        g.setFont (look::font (13.0f));
        g.drawFittedText ("Turn it up to play this instead.", area.withTrimmedTop (44).withTrimmedBottom (12), juce::Justification::topLeft, 3, 1.0f);
    }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        if (const int which = juce::roundToInt (owner.knob ("studioSource")); which != shown)
        {
            shown = which;
            repaint();
        }
    }

private:
    int shown = -1;
};

class BlendPanel final : public Panel
{
public:
    explicit BlendPanel (Processor& p)
        : Panel (p, "Blend"),
          choose ("Choose a sound", [this] { showMenu(); }),
          remove ("Remove", [this] { owner.choosePartner ({}); })
    {
        addKnob ("blend", "Level");
        addKnob ("blendOctave", "Octave");
        addAndMakeVisible (choose);
        addChildComponent (remove);
    }
    void resized() override
    {
        choose.setBounds (12, getHeight() - 46, 150, 30);
        remove.setBounds (164, getHeight() - 46, 74, 30);
        placeKnobs (getLocalBounds().withTrimmedBottom (12).removeFromBottom (100).removeFromRight (190).withTrimmedRight (8));
    }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        const auto now = owner.partnerName();
        for (auto& knob : knobs)
            knob->setDimmed (now.isEmpty());
        choose.setOn (true, accent);
        remove.setVisible (now.isNotEmpty());
        if (now != shown)
        {
            shown = now;
            repaint();
        }
    }
    void paint (juce::Graphics& g) override
    {
        Panel::paint (g);
        const auto area = getLocalBounds().withTrimmedLeft (18).withTrimmedRight (200).withTrimmedTop (50).withTrimmedBottom (50);
        g.setColour (shown.isEmpty() ? look::quiet : look::text);
        g.setFont (shown.isEmpty() ? look::font (13.5f) : look::title (22.0f));
        g.drawFittedText (shown.isEmpty() ? "Play a second sound under this one, with its own effects." : shown, area, juce::Justification::topLeft, 3, 1.0f);
    }

private:
    void showMenu()
    {
        juce::PopupMenu menu;
        std::vector<juce::String> names;
        auto categories = Processor::families();
        categories.add ("Mine");
        for (const auto& category : categories)
        {
            juce::PopupMenu group;
            for (const auto& preset : owner.presetList())
                if (preset.category == category && preset.name != owner.presetName() && Processor::canBeSecond (preset))
                {
                    names.push_back (preset.name);
                    group.addItem (int (names.size()), preset.name, true, preset.name == owner.partnerName());
                }
            if (group.getNumItems() > 0)
                menu.addSubMenu (category, group);
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (choose), [safe = juce::Component::SafePointer<BlendPanel> (this), names] (int choice)
        {
            if (safe != nullptr && choice > 0)
                safe->owner.choosePartner (names[size_t (choice - 1)]);
        });
    }

    TextButton choose;
    TextButton remove;
    juce::String shown { "-" };
};

class VoicePanel final : public Panel
{
public:
    explicit VoicePanel (Processor& p) : Panel (p, "Playing")
    {
        addKnob ("human", "Human");
        addKnob ("glide", "Glide");
        addKnob ("dynamics", "Touch");
        addKnob ("bendRange", "Bend");
        addSwitch ("voiceMode", "Mono");
    }
    void resized() override
    {
        switches[0]->setBounds (getWidth() - 88, 9, 74, 26);
        placeKnobs (getLocalBounds().withTrimmedBottom (12).removeFromBottom (100).reduced (10, 0));
    }
};

class EnvelopePanel final : public Panel
{
public:
    EnvelopePanel (Processor& p, int number) : Panel (p, "Envelope " + juce::String (number)), prefix ("env" + juce::String (number)), source (number == 1 ? ekaterina::Source::env1 : ekaterina::Source::env2)
    {
        for (const auto* name : { "Attack", "Decay", "Sustain", "Release" })
            addKnob (prefix + name, name).useSmallName();
    }
    void resized() override { placeKnobs (getLocalBounds().withTrimmedLeft (132).withTrimmedRight (8).withTrimmedBottom (8).removeFromBottom (92), 76); }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        std::array<float, 5> now { knobs.empty() ? 0.0f : owner.knob (prefix + "Attack"), owner.knob (prefix + "Decay"), owner.knob (prefix + "Sustain"), owner.knob (prefix + "Release"), owner.shownSource (source) };
        if (now != shown)
        {
            shown = now;
            repaint (0, 0, 134, getHeight());
        }
    }
    void paint (juce::Graphics& g) override
    {
        Panel::paint (g);
        const auto area = getLocalBounds().toFloat().withWidth (130.0f).withTrimmedLeft (18.0f).withTrimmedTop (48.0f).withTrimmedBottom (20.0f);
        const auto width = [] (float s) { return s <= ekaterina::instantAttack ? 0.0f : 0.28f * std::min (1.0f, std::sqrt (s / 5.0f)); };
        const float a = area.getX() + width (shown[0]) * area.getWidth();
        const float d = a + width (shown[1]) * area.getWidth();
        const float s = area.getBottom() - shown[2] * area.getHeight();
        const float hold = d + 0.12f * area.getWidth();
        juce::Path p;
        p.startNewSubPath (area.getBottomLeft());
        p.lineTo (a, area.getY());
        p.quadraticTo (a + 0.25f * (d - a), s, d, s);
        p.lineTo (hold, s);
        const float end = hold + width (shown[3]) * area.getWidth();
        p.quadraticTo (hold + 0.25f * (end - hold), area.getBottom(), end, area.getBottom());
        theme::glow (g, *this, p, area, accent, 7.0f);
        g.setFillType (theme::ink (*this, area, accent));
        g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved));
        p.closeSubPath();
        g.setFillType (theme::ink (*this, area, accent, 0.1f + 0.35f * juce::jlimit (0.0f, 1.0f, shown[4])));
        g.fillPath (p);
    }

private:
    juce::String prefix;
    ekaterina::Source source;
    std::array<float, 5> shown {};
};

class AmountBar final : public juce::Component
{
public:
    AmountBar (Processor& p, const juce::String& id) : parameter (knobParameter (p, id)), attachment (parameter, slider)
    {
        slider.setDoubleClickReturnValue (true, 0.0);
        slider.setTitle (parameter.getName (40));
        slider.onValueChange = [this] { repaint(); };
        addAndMakeVisible (slider);
    }
    void resized() override { slider.setBounds (getLocalBounds()); }
    void setAccent (juce::Colour c) { accent = c; }
    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f, 2.0f);
        g.setColour (juce::Colour (0xff231e28));
        g.fillRoundedRectangle (area, 5.0f);
        const float centre = area.getCentreX();
        const float x = area.getX() + parameter.getValue() * area.getWidth();
        g.setFillType (theme::ink (*this, area, accent, 0.5f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::min (x, centre), area.getY(), std::max (x, centre), area.getBottom()));
        g.setColour (look::text);
        g.setFont (look::font (12.5f));
        g.drawText (parameter.getCurrentValueAsText(), area, juce::Justification::centred);
    }

private:
    struct Bar final : juce::Slider
    {
        Bar() : juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox) {}
        void paint (juce::Graphics&) override {}
        double snapValue (double value, DragMode mode) override
        {
            const double step = std::abs (value) < 0.1 ? 0.01 : 0.05;
            return mode == notDragging || juce::ModifierKeys::currentModifiers.isShiftDown() ? value : step * std::round (value / step);
        }
    };
    juce::RangedAudioParameter& parameter;
    Bar slider;
    juce::SliderParameterAttachment attachment;
    juce::Colour accent { 0xffe3a869 };
};

/** Only what is connected, and one empty line to connect something else. */
class MatrixPanel final : public Panel
{
public:
    MatrixPanel (Processor& p, std::function<void()> act) : Panel (p, "Connections"), grew (std::move (act))
    {
        for (int i = 1; i <= ekaterina::routeCount; ++i)
        {
            const auto id = idOf (i - 1);
            auto& from = addChoice (id + "Source", int (ekaterina::Source::count));
            from.whenOff = "What moves";
            from.listed = [this] (int source) { return isEverydaySource (owner, ekaterina::Source (source)); };
            addChoice (id + "Target", int (ekaterina::modulationTargets.size())).whenOff = "Which knob";
            bars.push_back (std::make_unique<AmountBar> (p, id + "Amount"));
            addAndMakeVisible (*bars.back());
            removers.push_back (std::make_unique<TextButton> (juce::String::fromUTF8 ("\xc3\x97"), [this, id]
            {
                for (const auto* part : { "Source", "Target", "Amount" })
                    setWithGesture (knobParameter (owner, id + part), 0.0f);
            }));
            removers.back()->setTitle ("Remove this connection");
            addAndMakeVisible (*removers.back());
        }
        shown = lines();
    }
    int wantedHeight() const { return titleHeight + (int (shown.size()) + 1) / 2 * rowHeight + 8; }
    void resized() override
    {
        const int column = (getWidth() - 32 - 20) / 2;
        for (int i = 0; i < ekaterina::routeCount; ++i)
        {
            const auto place = std::find (shown.begin(), shown.end(), i);
            const bool here = place != shown.end();
            const auto k = size_t (i);
            for (auto* c : std::initializer_list<juce::Component*> { choices[2 * k].get(), choices[2 * k + 1].get(), bars[k].get(), removers[k].get() })
                c->setVisible (here);
            if (! here)
                continue;
            const int n = int (place - shown.begin());
            auto row = juce::Rectangle<int> (16 + (n % 2) * (column + 20), titleHeight + (n / 2) * rowHeight, column, 27);
            choices[2 * k]->setBounds (row.removeFromLeft (132));
            row.removeFromLeft (6);
            choices[2 * k + 1]->setBounds (row.removeFromLeft (112));
            row.removeFromLeft (6);
            removers[k]->setBounds (row.removeFromRight (26));
            bars[k]->setBounds (row);
        }
    }
    void advance (float seconds) override
    {
        Panel::advance (seconds);
        for (size_t i = 0; i < bars.size(); ++i)
        {
            bars[i]->setAccent (accent);
            bars[i]->setAlpha (isUsed (int (i)) ? 1.0f : 0.35f);
            removers[i]->setAlpha (isUsed (int (i)) ? 1.0f : 0.0f);
        }
        if (auto now = lines(); now != shown)
        {
            const bool taller = now.size() != shown.size();
            shown = std::move (now);
            if (taller)
                grew();
            resized();
        }
    }

private:
    static constexpr int rowHeight = 31;
    static juce::String idOf (int i) { return "mod" + juce::String (i + 1); }
    bool isUsed (int i) const { return owner.knob (idOf (i) + "Source") > 0.5f || owner.knob (idOf (i) + "Target") > 0.5f; }
    std::vector<int> lines() const
    {
        std::vector<int> list;
        bool spare = false;
        for (int i = 0; i < ekaterina::routeCount; ++i)
            if (isUsed (i) || ! std::exchange (spare, true))
                list.push_back (i);
        return list;
    }

    std::function<void()> grew;
    std::vector<int> shown;
    std::vector<std::unique_ptr<AmountBar>> bars;
    std::vector<std::unique_ptr<TextButton>> removers;
};
}

Panel::Panel (Processor& p, const juce::String& t) : owner (p), title (t) {}

Knob& Panel::addKnob (const juce::String& id, const juce::String& label)
{
    knobs.push_back (std::make_unique<Knob> (owner, id, label));
    addAndMakeVisible (*knobs.back());
    return *knobs.back();
}

ChoiceButton& Panel::addChoice (const juce::String& id, int count, const juce::String& prefix)
{
    choices.push_back (std::make_unique<ChoiceButton> (owner, id, count, prefix));
    addAndMakeVisible (*choices.back());
    return *choices.back();
}

SwitchButton& Panel::addSwitch (const juce::String& id, const juce::String& label)
{
    switches.push_back (std::make_unique<SwitchButton> (owner, id, label));
    addAndMakeVisible (*switches.back());
    return *switches.back();
}

void Panel::placeKnobs (juce::Rectangle<int> row, int widest)
{
    const int width = row.getWidth() / std::max (1, int (knobs.size()));
    for (auto& knob : knobs)
        knob->setBounds (row.removeFromLeft (width).withSizeKeepingCentre (std::min (width, widest), row.getHeight()));
}

void Panel::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
    for (auto& knob : knobs)
        knob->setAccent (c);
    for (auto& choice : choices)
        choice->setAccent (c);
    for (auto& s : switches)
        s->setAccent (c);
}

void Panel::advance (float)
{
    for (auto& knob : knobs)
        knob->followModulation();
    for (auto& choice : choices)
        choice->refresh();
    for (auto& s : switches)
        s->refresh();
}

void Panel::paint (juce::Graphics& g)
{
    g.setFillType (theme::surface (*this, getLocalBounds().toFloat(), look::panel, accent));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
    g.setColour (look::text);
    g.setFont (look::font (15.5f, true));
    g.drawText (title, 16, 10, getWidth() - 60, 22, juce::Justification::centredLeft);
}

void Page::setAccent (juce::Colour c)
{
    for (auto& panel : panels)
        panel->setAccent (c);
}

void Page::advance (float seconds)
{
    for (auto& panel : panels)
        panel->advance (seconds);
}

SoundPage::SoundPage (Processor& p)
{
    add<LayersPanel> (p);
    add<FilterPanel> (p);
    add<StudioPanel> (p);
    add<BlendPanel> (p);
    add<VoicePanel> (p);
}

void SoundPage::resized()
{
    const int half = (getWidth() - gap) / 2;
    const int row = (getHeight() - 2 * gap) / 3;
    panels[0]->setBounds (0, 0, getWidth(), row);
    for (int i = 0; i < 4; ++i)
        panels[size_t (i + 1)]->setBounds ((i % 2) * (half + gap), (1 + i / 2) * (row + gap), half, row);
}

MotionPage::MotionPage (Processor& p)
{
    add<LfoPanel> (p);
    add<EnvelopePanel> (p, 1);
    add<EnvelopePanel> (p, 2);
    add<MatrixPanel> (p, [this] { resized(); });
}

void MotionPage::resized()
{
    const int half = (getWidth() - gap) / 2;
    const int bottom = static_cast<MatrixPanel&> (*panels[3]).wantedHeight();
    const int middle = 118;
    const int top = getHeight() - bottom - middle - 2 * gap;
    panels[0]->setBounds (0, 0, getWidth(), top);
    for (int i = 0; i < 2; ++i)
        panels[size_t (1 + i)]->setBounds (i * (half + gap), top + gap, half, middle);
    panels[3]->setBounds (0, getHeight() - bottom, getWidth(), bottom);
}

SaveBox::SaveBox (Processor& p) : owner (p), confirm ("Save", [this] { save(); }), cancel ("Cancel", [this] { close(); })
{
    name.setFont (look::font (17.0f));
    name.setIndents (12, 9);
    name.setInputRestrictions (28);
    name.setTitle ("Name of the sound");
    name.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0f0c11));
    name.setColour (juce::TextEditor::textColourId, look::text);
    name.setColour (juce::TextEditor::outlineColourId, look::line);
    name.setColour (juce::TextEditor::focusedOutlineColourId, look::quiet);
    name.onReturnKey = [this] { save(); };
    name.onEscapeKey = [this] { close(); };
    for (auto* c : std::initializer_list<juce::Component*> { &name, &confirm, &cancel })
        addAndMakeVisible (c);
}

void SaveBox::open()
{
    const auto* preset = owner.activePreset();
    name.setText (preset != nullptr && preset->category == "Mine" ? preset->name : owner.presetName() + " mine");
    confirm.setOn (true, look::accentFor ("Mine"));
    setVisible (true);
    toFront (false);
    name.selectAll();
    name.beginTyping();
}

void SaveBox::close()
{
    name.endTyping();
    setVisible (false);
}

void SaveBox::save()
{
    if (name.getText().trim().isEmpty())
        return;
    owner.saveSound (name.getText().trim());
    close();
}

void SaveBox::mouseDown (const juce::MouseEvent& e)
{
    if (! box().contains (e.getPosition()))
        close();
}

void SaveBox::resized()
{
    auto area = box().reduced (22);
    area.removeFromTop (34);
    name.setBounds (area.removeFromTop (40));
    auto row = area.removeFromBottom (34);
    confirm.setBounds (row.removeFromRight (90));
    cancel.setBounds (row.removeFromRight (90));
}

void SaveBox::paint (juce::Graphics& g)
{
    g.fillAll (look::background.withAlpha (0.72f));
    g.setColour (juce::Colour (0xff1c1820));
    g.fillRoundedRectangle (box().toFloat(), 12.0f);
    g.setColour (look::text);
    g.setFont (look::font (17.0f, true));
    g.drawText ("Save this sound", box().reduced (22).removeFromTop (24), juce::Justification::centredLeft);
}
