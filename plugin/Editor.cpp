#include "Editor.h"

#include <cmath>

namespace
{
constexpr int margin = 22;
constexpr int headerHeight = 58;
constexpr int browserWidth = 264;
constexpr int keyboardHeight = 108;
constexpr int stageLeft = margin + browserWidth + 24;
constexpr int stageHeight = Editor::baseHeight - headerHeight - keyboardHeight - margin - 16;
}

Editor::Editor (Processor& p)
    : AudioProcessorEditor (p),
      owner (p),
      canvas (*this),
      browser (p),
      previous (false, [this] { owner.stepPreset (-1); }),
      next (true, [this] { owner.stepPreset (1); }),
      play ("Play", [this] { showEffects (false); }),
      effectsTab ("Effects", [this] { showEffects (true); }),
      rootDown ("Root down", [this] { owner.shiftRoot (owner.presetName(), -1); }),
      rootUp ("Root up", [this] { owner.shiftRoot (owner.presetName(), 1); }),
      volume (p),
      keyboard (p)
{
    addAndMakeVisible (canvas);
    canvas.setBounds (0, 0, baseWidth, baseHeight);
    for (auto* c : std::initializer_list<juce::Component*> { &eclipse, &browser, &plate, &previous, &next, &play, &effectsTab, &volume, &keyboard })
        canvas.addAndMakeVisible (c);
    canvas.addChildComponent (rootDown);
    canvas.addChildComponent (rootUp);
    plate.setInterceptsMouseClicks (false, false);

    const std::vector<std::pair<juce::String, juce::String>> main { { "tone", "Tone" }, { "air", "Air" }, { "drive", "Drive" }, { "tape", "Wobble" }, { "echo", "Echo" },
                                                                   { "space", "Space" }, { "attack", "Attack" }, { "release", "Release" }, { "dynamics", "Touch" } };
    for (const auto& [id, label] : main)
    {
        knobs.push_back (std::make_unique<Knob> (p, id, label));
        canvas.addAndMakeVisible (*knobs.back());
    }
    using Kind = EffectModule::Kind;
    const auto add = [this, &p] (Kind kind, const char* title, const std::vector<std::pair<juce::String, juce::String>>& controls)
    {
        modules.push_back (std::make_unique<EffectModule> (p, kind, title, controls));
        canvas.addChildComponent (*modules.back());
    };
    add (Kind::drive, "Drive", { { "drive", "Amount" }, { "driveTone", "Tone" } });
    add (Kind::lofi, "Lo-Fi", { { "lofi", "Crush" }, { "lofiGrit", "Grit" } });
    add (Kind::tape, "Tape", { { "tape", "Wobble" }, { "tapeAge", "Age" } });
    add (Kind::chorus, "Chorus", { { "chorus", "Mix" }, { "chorusRate", "Rate" } });
    add (Kind::echo, "Echo", { { "echo", "Mix" }, { "echoTime", "Time" }, { "echoRepeats", "Repeats" } });
    add (Kind::space, "Space", { { "space", "Mix" }, { "spaceLength", "Length" } });
    add (Kind::pump, "Pump", { { "pump", "Depth" }, { "pumpRate", "Rate" } });
    add (Kind::image, "Stereo", { { "air", "Air" }, { "width", "Width" }, { "bendRange", "Bend" } });

    const int stageWidth = baseWidth - stageLeft - margin;
    browser.setBounds (margin, headerHeight, browserWidth, stageHeight);
    eclipse.setBounds (stageLeft, headerHeight - 14, stageWidth, stageHeight - 104);
    const auto centre = eclipse.getBounds().getCentre();
    plate.setBounds (juce::Rectangle<int> (212, 150).withCentre (centre));
    previous.setBounds (juce::Rectangle<int> (44, 60).withCentre ({ centre.x - 330, centre.y }));
    next.setBounds (juce::Rectangle<int> (44, 60).withCentre ({ centre.x + 330, centre.y }));
    rootDown.setBounds (stageLeft + 6, eclipse.getBottom() - 34, 92, 28);
    rootUp.setBounds (stageLeft + 104, eclipse.getBottom() - 34, 80, 28);
    play.setBounds (stageLeft + stageWidth / 2 - 96, 14, 92, 32);
    effectsTab.setBounds (stageLeft + stageWidth / 2 + 4, 14, 92, 32);
    volume.setBounds (baseWidth - margin - 210, 16, 210, 28);
    keyboard.setBounds (margin, baseHeight - margin - keyboardHeight, baseWidth - 2 * margin, keyboardHeight);
    keyboard.setKeyWidth (float (keyboard.getWidth()) / 49.0f);
    keyboard.setBlackNoteLengthProportion (0.62f);

    const int knobWidth = stageWidth / int (knobs.size());
    for (size_t i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (stageLeft + int (i) * knobWidth, headerHeight + stageHeight - 104, knobWidth, 94);
    constexpr int gap = 12;
    const int moduleWidth = (stageWidth - 3 * gap) / 4;
    const int moduleHeight = (stageHeight - gap) / 2;
    for (size_t i = 0; i < modules.size(); ++i)
        modules[i]->setBounds (stageLeft + int (i % 4) * (moduleWidth + gap), headerHeight + int (i / 4) * (moduleHeight + gap), moduleWidth, moduleHeight);

    for (int n = 0; n < 128; ++n)
        seenHits[size_t (n)] = owner.noteHits (n);
    showEffects (false);
    setResizable (true, true);
    setResizeLimits (baseWidth * 6 / 10, baseHeight * 6 / 10, baseWidth * 17 / 10, baseHeight * 17 / 10);
    getConstrainer()->setFixedAspectRatio (double (baseWidth) / double (baseHeight));
    setSize (baseWidth, baseHeight);
    tick (0.016f);
    startTimerHz (60);
}

Editor::~Editor() { stopTimer(); }

void Editor::showEffects (bool on)
{
    effectsShown = on;
    for (auto* c : std::initializer_list<juce::Component*> { &eclipse, &plate, &previous, &next })
        c->setVisible (! on);
    for (auto& knob : knobs)
        knob->setVisible (! on);
    for (auto& module : modules)
        module->setVisible (on);
    tick (0.0f);
}

const Processor::Preset* Editor::currentPreset() const
{
    return owner.activePreset();
}

void Editor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double elapsed = now - lastTick;
    if (! eclipse.isMoving() && elapsed < 48.0)
    {
        bool played = false;
        for (int n = 0; n < 128 && ! played; ++n)
            played = owner.noteHits (n) != seenHits[size_t (n)];
        if (! played)
            return;
    }
    lastTick = now;
    tick (float (juce::jlimit (0.0, 0.1, elapsed / 1000.0)));
}

void Editor::tick (float seconds)
{
    const auto* preset = currentPreset();
    const auto target = look::accentFor (preset != nullptr ? preset->category : juce::String ("Keys"));
    accent = accent.interpolatedWith (target, std::min (1.0f, 5.0f * seconds));
    if (std::abs (accent.getRed() - target.getRed()) + std::abs (accent.getGreen() - target.getGreen()) + std::abs (accent.getBlue() - target.getBlue()) < 14)
        accent = target;

    const float peak = owner.outputPeak();
    const float level = peak > 1.0e-5f ? juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (peak) / 48.0f) : 0.0f;
    for (int n = 0; n < 128; ++n)
    {
        eclipse.hold (n, owner.noteLevel (n));
        if (const int hits = owner.noteHits (n); hits != seenHits[size_t (n)])
        {
            seenHits[size_t (n)] = hits;
            eclipse.strike (n, std::max (0.4f, owner.noteLevel (n)));
        }
    }
    eclipse.advance (seconds, 0.6f * level * level, owner.pumpGain(), accent);
    if (effectsShown)
        for (auto& module : modules)
        {
            module->setAccent (accent);
            module->advance (seconds, level);
        }
    for (auto& knob : knobs)
        knob->setAccent (accent);
    browser.refresh();
    browser.setAccent (accent);
    keyboard.setAccent (accent);
    keyboard.followHost();
    volume.setLevel (peak, accent);
    play.setOn (! effectsShown, accent);
    effectsTab.setOn (effectsShown, accent);
    const bool mine = preset != nullptr && preset->category == "Mine" && ! effectsShown;
    rootDown.setVisible (mine);
    rootUp.setVisible (mine);

    const auto name = preset != nullptr ? preset->name : owner.presetName();
    const auto description = preset != nullptr ? preset->description : juce::String();
    const auto notice = owner.notice();
    if (name != plate.name || description != plate.description || notice != plate.notice)
    {
        plate.name = name;
        plate.description = description;
        plate.notice = notice;
        plate.repaint();
    }
}

void Editor::NamePlate::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();
    g.setColour (look::text);
    g.setFont (look::title (29.0f));
    g.drawFittedText (name, area.removeFromTop (82), juce::Justification::centredBottom, 2, 0.85f);
    area.removeFromTop (6);
    g.setColour (notice.isNotEmpty() ? look::text : look::quiet);
    g.setFont (look::font (13.5f));
    g.drawFittedText (notice.isNotEmpty() ? notice : description, area.reduced (12, 0), juce::Justification::centredTop, 3, 1.0f);
}

void Editor::paint (juce::Graphics& g) { g.fillAll (look::background); }

void Editor::paintCanvas (juce::Graphics& g)
{
    g.fillAll (look::background);
    g.setColour (look::text);
    g.setFont (look::title (23.0f));
    g.drawText ("Ekaterina", margin + 12, 12, browserWidth, 34, juce::Justification::centredLeft);
}

void Editor::resized()
{
    canvas.setTransform (juce::AffineTransform::scale (float (getWidth()) / float (baseWidth), float (getHeight()) / float (baseHeight)));
}

bool Editor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg");
}

void Editor::filesDropped (const juce::StringArray& files, int, int)
{
    browser.setDropping (false);
    owner.importSound (juce::File (files[0]));
}
