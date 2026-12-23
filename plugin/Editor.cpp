#include "Editor.h"

#include <cmath>
#include <utility>

namespace
{
constexpr int margin = 22;
constexpr int headerHeight = 58;
constexpr int browserWidth = 264;
constexpr int keyboardHeight = 108;
constexpr int stageLeft = margin + browserWidth + 24;
constexpr int chipsHeight = 34;
constexpr int stripWidth = 38;
constexpr double colourInterval = 50.0;
constexpr double restingInterval = 32.0;
constexpr double restingColourInterval = 100.0;
constexpr float slowColours = 0.4f;
constexpr double soundHold = 250.0;
constexpr float restingEclipse = 0.095f;
constexpr int stageHeight = Editor::baseHeight - headerHeight - keyboardHeight - margin - chipsHeight - 26;
}

Editor::Editor (Processor& p)
    : AudioProcessorEditor (p),
      owner (p),
      canvas (*this),
      browser (p),
      previous (false, [this] { owner.stepPreset (-1); }),
      next (true, [this] { owner.stepPreset (1); }),
      undoButton ("Undo", [this] { owner.undo(); }),
      redoButton ("Redo", [this] { owner.redo(); }),
      sideButton ("A / B", [this] { owner.swapSides(); }),
      saveButton ("Save", [this] { saveBox.open(); }),
      qualityButton ("HQ", [this] { showQualityMenu(); }),
      settingsButton ("Settings", [this] { showSettings (! settingsShown()); }),
      settings ([this] { showSettings (false); }),
      soundPage (p),
      motionPage (p),
      samplesPage (p),
      voiceBrowser (p),
      bendStrip ("Bend", true, [this] (float v) { owner.sendBend (v); }),
      wheelStrip ("Mod", false, [this] (float v) { owner.sendWheel (v); }),
      saveBox (p),
      rootDown ("Root down", [this] { owner.shiftRoot (owner.presetName(), -1); }),
      rootUp ("Root up", [this] { owner.shiftRoot (owner.presetName(), 1); }),
      volume (p),
      keyboard (p)
{
    theme::load();
    canvas.setComponentID (theme::canvasId);
    styleMenus (menuLook);
    setLookAndFeel (&menuLook);
    const juce::StringArray names { "Play", "Sound", "Motion", "Effects", "Samples" };
    for (int i = 0; i < int (tabs.size()); ++i)
        tabs[size_t (i)] = std::make_unique<TextButton> (names[i], [this, i] { show (View (i)); });
    addAndMakeVisible (canvas);
    canvas.addMouseListener (this, true);
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        keyboard.playFromComputerKeys();
    canvas.setBounds (0, 0, baseWidth, baseHeight);
    for (auto* c : std::initializer_list<juce::Component*> { &eclipse, &browser, &plate, &previous, &next, tabs[0].get(), tabs[1].get(), tabs[2].get(), tabs[3].get(), tabs[4].get(),
                                                                  &undoButton, &redoButton, &sideButton, &saveButton, &qualityButton, &settingsButton, &volume, &keyboard, &bendStrip, &wheelStrip })
        canvas.addAndMakeVisible (c);
    using ekaterina::Source;
    for (const auto source : { Source::lfo1, Source::lfo2, Source::env1, Source::env2, Source::velocity, Source::wheel, Source::pressure, Source::slide, Source::note, Source::random,
                               Source::macro1, Source::macro2, Source::macro3, Source::macro4 })
    {
        chips.push_back (std::make_unique<SourceChip> (p, source));
        canvas.addAndMakeVisible (*chips.back());
    }
    canvas.addChildComponent (soundPage);
    canvas.addChildComponent (motionPage);
    canvas.addChildComponent (samplesPage);
    canvas.addChildComponent (voiceBrowser);
    canvas.addChildComponent (settings);
    canvas.addChildComponent (saveBox);
    canvas.addChildComponent (rootDown);
    canvas.addChildComponent (rootUp);
    canvas.addChildComponent (message);
    message.setInterceptsMouseClicks (false, false);
    plate.setInterceptsMouseClicks (false, false);

    const std::vector<std::pair<juce::String, juce::String>> main { { "tone", "Tone" }, { "air", "Air" }, { "drive", "Drive" }, { "tape", "Wobble" }, { "echo", "Echo" },
                                                                   { "space", "Reverb" }, { "attack", "Attack" }, { "release", "Release" }, { "dynamics", "Touch" } };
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
    add (Kind::space, "Reverb", { { "space", "Mix" }, { "spaceLength", "Length" } });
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
    for (int i = 0; i < int (tabs.size()); ++i)
        tabs[size_t (i)]->setBounds (stageLeft + i * 80, 14, 78, 32);
    int x = stageLeft + int (tabs.size()) * 80 + 10;
    for (const auto& [button, width] : std::initializer_list<std::pair<TextButton*, int>> { { &undoButton, 54 }, { &redoButton, 54 }, { &sideButton, 56 }, { &saveButton, 54 }, { &qualityButton, 46 } })
    {
        button->setBounds (x, 14, width, 32);
        x += width + 2;
    }
    settingsButton.setBounds (margin + browserWidth - 78, 14, 78, 32);
    settings.setBounds (margin, headerHeight, browserWidth, stageHeight);
    volume.setBounds (x + 14, 16, baseWidth - margin - x - 14, 28);
    soundPage.setBounds (stageLeft, headerHeight, stageWidth, stageHeight);
    motionPage.setBounds (stageLeft, headerHeight, stageWidth, stageHeight);
    samplesPage.setBounds (stageLeft, headerHeight, stageWidth, stageHeight);
    voiceBrowser.setBounds (margin, headerHeight, browserWidth, stageHeight);
    saveBox.setBounds (canvas.getLocalBounds());
    const int keyboardTop = baseHeight - margin - keyboardHeight;
    const int chipsTop = keyboardTop - chipsHeight - 8;
    message.setBounds (stageLeft, headerHeight + stageHeight, stageWidth, chipsTop - headerHeight - stageHeight);
    const float chipWidth = float (baseWidth - 2 * margin) / float (chips.size());
    for (size_t i = 0; i < chips.size(); ++i)
        chips[i]->setBounds (margin + juce::roundToInt (float (i) * chipWidth), chipsTop, juce::roundToInt (chipWidth), chipsHeight - 4);
    bendStrip.setBounds (margin, keyboardTop, stripWidth, keyboardHeight);
    wheelStrip.setBounds (margin + stripWidth, keyboardTop, stripWidth, keyboardHeight);
    keyboard.setBounds (margin + 2 * stripWidth + 8, keyboardTop, baseWidth - 2 * margin - 2 * stripWidth - 8, keyboardHeight);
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
    show (View::play);
    setResizable (true, true);
    setResizeLimits (baseWidth * 6 / 10, baseHeight * 6 / 10, baseWidth * 17 / 10, baseHeight * 17 / 10);
    getConstrainer()->setFixedAspectRatio (double (baseWidth) / double (baseHeight));
    setSize (baseWidth, baseHeight);
    tick (0.016f);
    startTimerHz (60);
}

Editor::~Editor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void Editor::mouseDown (const juce::MouseEvent& e)
{
    auto* field = dynamic_cast<TypingField*> (juce::Component::getCurrentlyFocusedComponent());
    if (field != nullptr && isParentOf (field) && e.eventComponent != field && ! field->isParentOf (e.eventComponent))
        field->endTyping();
}

void Editor::show (View v)
{
    view = v;
    for (auto* c : std::initializer_list<juce::Component*> { &eclipse, &plate, &previous, &next })
        c->setVisible (view == View::play);
    for (auto& knob : knobs)
        knob->setVisible (view == View::play);
    for (auto& module : modules)
        module->setVisible (view == View::effects);
    soundPage.setVisible (view == View::sound);
    motionPage.setVisible (view == View::motion);
    samplesPage.setVisible (view == View::samples);
    placeColumn();
    if (view == View::play)
    {
        eclipse.catchUp();
        eclipseWait = restingEclipse;
    }
    if (view == View::samples)
        owner.openVoices();
    tick (0.0f);
}

void Editor::placeColumn()
{
    voiceBrowser.setVisible (view == View::samples && ! settings.isVisible());
    browser.setVisible (view != View::samples && ! settings.isVisible());
}

void Editor::showSettings (bool open)
{
    if (settings.isVisible() == open)
        return;
    settings.refresh();
    settings.setVisible (open);
    placeColumn();
}

bool Editor::followTheme()
{
    theme::advance();
    if (settings.isVisible())
        settings.refresh();
    settings.setAccent (accent);
    settingsButton.setOn (settings.isVisible(), accent);
    const bool moving = theme::isMoving();
    const double now = juce::Time::getMillisecondCounterHiRes();
    const bool relit = std::abs (theme::strength() - shownLight) > 1.0e-4f;
    const bool changed = moving || coloursMoved || relit;
    const bool often = relit || isSounding() || theme::speed() > slowColours;
    if (! changed || (moving && now - lastColours < (often ? colourInterval : restingColourInterval)))
        return false;
    lastColours = now;
    coloursMoved = moving;
    shownLight = theme::strength();
    canvas.repaint();
    return true;
}

void Editor::showQualityMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Studio quality runs the engine at twice the sample rate");
    menu.addItem (1, "Off", true, owner.quality() == Processor::Quality::normal);
    menu.addItem (2, "Only when exporting", true, owner.quality() == Processor::Quality::studioExport);
    menu.addItem (3, "Always (about twice the CPU)", true, owner.quality() == Processor::Quality::studioAlways);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (qualityButton), [safe = juce::Component::SafePointer<Editor> (this)] (int choice)
    {
        if (safe != nullptr && choice > 0)
            safe->owner.setQuality (Processor::Quality (choice - 1));
    });
}

bool Editor::dropsSpace (int x, int y) const
{
    return view == View::effects && float (x) * float (baseWidth) / float (std::max (1, getWidth())) > float (stageLeft) && y < getHeight() * (headerHeight + stageHeight) / baseHeight;
}

void Editor::fileDragMove (const juce::StringArray&, int x, int y)
{
    showSettings (false);
    if (view == View::samples)
    {
        voiceBrowser.setDropping (true);
        return;
    }
    const bool space = dropsSpace (x, y);
    browser.setDropping (! space);
    if (space != spaceHot)
        owner.showNotice (space ? "Let go to use it as a reverb" : juce::String());
    spaceHot = space;
}

void Editor::fileDragExit (const juce::StringArray&)
{
    browser.setDropping (false);
    voiceBrowser.setDropping (false);
    spaceHot = false;
}

const Processor::Preset* Editor::currentPreset() const
{
    return owner.activePreset();
}

bool Editor::isSounding() const { return juce::Time::getMillisecondCounterHiRes() - lastSound < soundHold; }

bool Editor::isResting() const { return ! isSounding() && ! (view == View::play && eclipse.isMoving()); }

void Editor::timerCallback()
{
    if (! isShowing())
        return;
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double elapsed = now - lastTick;
    if (isResting() && elapsed < restingInterval)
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
    const auto target = look::accentFor (view == View::samples ? juce::String ("Samples") : preset != nullptr ? preset->category : juce::String ("Keys"));
    accent = accent.interpolatedWith (target, std::min (1.0f, 5.0f * seconds));
    if (std::abs (accent.getRed() - target.getRed()) + std::abs (accent.getGreen() - target.getGreen()) + std::abs (accent.getBlue() - target.getBlue()) < 14)
        accent = target;
    const float peak = owner.outputPeak();
    if (peak > 1.0e-5f)
        lastSound = juce::Time::getMillisecondCounterHiRes();
    const bool recoloured = followTheme();

    const float level = peak > 1.0e-5f ? juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (peak) / 48.0f) : 0.0f;
    for (int n = 0; n < 128; ++n)
    {
        eclipse.hold (n, owner.noteLevel (n));
        if (const int hits = owner.noteHits (n); hits != seenHits[size_t (n)])
        {
            seenHits[size_t (n)] = hits;
            lastSound = juce::Time::getMillisecondCounterHiRes();
            if (view == View::play)
                eclipse.strike (n, std::max (0.4f, owner.noteLevel (n)));
        }
    }
    eclipseWait += seconds;
    if (view == View::play && (recoloured || accent != eclipseAccent || std::abs (theme::strength() - eclipseLight) > 1.0e-4f || eclipseWait >= restingEclipse || ! isResting()))
    {
        eclipse.advance (std::exchange (eclipseWait, 0.0f), 0.6f * level * level, owner.pumpGain(), accent);
        eclipseAccent = accent;
        eclipseLight = theme::strength();
    }
    if (view == View::effects)
        for (auto& module : modules)
        {
            module->setAccent (accent);
            module->advance (seconds, level);
        }
    for (auto& knob : knobs)
    {
        knob->setAccent (accent);
        if (view == View::play)
            knob->followModulation();
    }
    for (auto* page : std::initializer_list<Page*> { &soundPage, &motionPage })
        if (page->isVisible())
        {
            page->setAccent (accent);
            page->advance (seconds);
        }
    if (view == View::samples)
    {
        samplesPage.tick (seconds, accent);
        voiceBrowser.refresh();
        voiceBrowser.setAccent (accent);
    }
    for (auto& chip : chips)
        chip->follow (accent);
    bendStrip.setAccent (accent);
    wheelStrip.setAccent (accent);
    browser.refresh();
    browser.setAccent (accent);
    keyboard.setAccent (accent);
    keyboard.followHost();
    volume.setLevel (peak, accent);
    for (size_t i = 0; i < tabs.size(); ++i)
        tabs[i]->setOn (view == View (i), accent);
    tabs[4]->setLabel (owner.samplesMode() > 0 ? juce::String::fromUTF8 ("Samples \xe2\x80\xa2") : juce::String ("Samples"));
    undoButton.setAlpha (owner.canUndo() ? 1.0f : 0.35f);
    redoButton.setAlpha (owner.canRedo() ? 1.0f : 0.35f);
    sideButton.setLabel (owner.activeSide() == 0 ? "A / b" : "a / B");
    qualityButton.setOn (owner.quality() != Processor::Quality::normal, accent);
    if (const auto current = preset != nullptr ? preset->name : juce::String(); current != rootChecked)
    {
        rootChecked = current;
        rootKnown = preset != nullptr && preset->category == "Mine" && owner.hasRoot (current);
    }
    const bool mine = rootKnown && view == View::play;
    rootDown.setVisible (mine);
    rootUp.setVisible (mine);

    const auto name = preset != nullptr ? preset->name : owner.presetName();
    const auto description = preset != nullptr ? preset->description : juce::String();
    const auto warning = owner.notice();
    const auto notice = warning.isEmpty() && owner.samplesMode() == 1 ? "The keys play " + owner.voiceName() + ". Choose Sound in Samples to hear this one." : warning;
    if (name != plate.name || description != plate.description || notice != plate.notice)
    {
        plate.name = name;
        plate.description = description;
        plate.notice = notice;
        plate.repaint();
    }
    message.setVisible (warning.isNotEmpty() && view != View::play && view != View::samples);
    if (warning != message.text)
    {
        message.text = warning;
        message.repaint();
    }
}

juce::String Editor::shownMessage() const
{
    return view == View::play ? plate.notice : view == View::samples ? owner.notice() : message.isVisible() ? message.text : juce::String();
}

void Editor::MessageLine::paint (juce::Graphics& g)
{
    g.setColour (look::text);
    g.setFont (look::font (13.0f));
    g.drawFittedText (text, getLocalBounds(), juce::Justification::centred, 1, 0.8f);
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
    g.setFillType (theme::surface (canvas, canvas.getLocalBounds().toFloat(), look::background, accent));
    g.fillRect (canvas.getLocalBounds());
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

void Editor::filesDropped (const juce::StringArray& files, int x, int y)
{
    browser.setDropping (false);
    voiceBrowser.setDropping (false);
    spaceHot = false;
    if (view == View::samples)
        owner.importVoice (juce::File (files[0]));
    else if (dropsSpace (x, y))
        owner.importSpace (juce::File (files[0]));
    else
        owner.importSound (juce::File (files[0]));
}
