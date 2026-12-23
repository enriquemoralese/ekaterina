#include "Settings.h"

SettingsPanel::Fader::Fader (const juce::String& name, float usual, theme::Setting setting, std::function<void (float)> act) : label (name)
{
    slider.setRange (0.0, 1.0, 0.02);
    slider.setDoubleClickReturnValue (true, double (usual));
    slider.setTitle (name);
    slider.onValueChange = [this, tell = std::move (act)]
    {
        tell (float (slider.getValue()));
        repaint();
    };
    slider.onDragEnd = [setting] { theme::save (setting); };
    addAndMakeVisible (slider);
}

void SettingsPanel::Fader::show (float value)
{
    if (std::abs (float (slider.getValue()) - value) > 0.005f)
    {
        slider.setValue (double (value), juce::dontSendNotification);
        repaint();
    }
}

void SettingsPanel::Fader::resized() { slider.setBounds (-6, 18, getWidth() + 12, 28); }

void SettingsPanel::Fader::paint (juce::Graphics& g)
{
    g.setFont (look::font (13.5f));
    g.setColour (slider.isMouseOverOrDragging() ? look::text : look::quiet);
    const auto top = getLocalBounds().removeFromTop (20);
    g.drawText (label, top, juce::Justification::centredLeft);
    g.drawText (juce::String (juce::roundToInt (100.0 * slider.getValue())) + " %", top, juce::Justification::centredRight);
    const auto bar = getLocalBounds().toFloat().withTop (30.0f).withHeight (4.0f);
    const float x = juce::jlimit (6.0f, float (getWidth()) - 6.0f, float (slider.getX()) + slider.getPositionOfValue (slider.getValue()));
    g.setColour (look::line);
    g.fillRoundedRectangle (bar, 2.0f);
    g.setFillType (theme::ink (*this, bar, accent));
    g.fillRoundedRectangle (bar.withRight (x), 2.0f);
    g.setColour (look::text);
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ x, bar.getCentreY() }));
}

SettingsPanel::SettingsPanel (Processor& p, std::function<void()> close)
    : done ("Done", std::move (close)),
      brightness ("Brightness", theme::usualBrightness, theme::Setting::brightness, [] (float v) { theme::setBrightness (v); }),
      speed ("Speed", theme::usualSpeed, theme::Setting::speed, [] (float v) { theme::setSpeed (v); }),
      quality ("Studio quality", { "Off", "Export", "Always" }, [&p] { return int (p.quality()); }, [&p] (int i) { p.setQuality (Processor::Quality (i)); }),
      sides ("Compare two versions", { "A", "B" }, [&p] { return p.activeSide(); }, [&p] (int i) { if (i != p.activeSide()) p.swapSides(); }),
      mpe (p, "mpe", 2)
{
    setTitle ("Settings");
    addAndMakeVisible (done);
    addChildComponent (brightness);
    addChildComponent (speed);
    for (auto* choice : { &quality, &sides, &mpe })
        addAndMakeVisible (*choice);
    refresh();
}

void SettingsPanel::resized()
{
    done.setBounds (getWidth() - 74, 10, 64, 30);
    brightness.setBounds (20, 340, getWidth() - 40, 46);
    speed.setBounds (20, 392, getWidth() - 40, 46);
    int y = 456;
    for (auto* choice : { &quality, &sides, &mpe })
    {
        choice->setBounds (84, y, getWidth() - 100, 28);
        y += 38;
    }
}

void SettingsPanel::setAccent (juce::Colour c)
{
    if (accent != c)
    {
        accent = c;
        repaint();
    }
    brightness.setAccent (c);
    speed.setAccent (c);
    for (auto* choice : { &quality, &sides, &mpe })
        choice->setAccent (c);
}

void SettingsPanel::refresh()
{
    const bool coloured = theme::chosen() != theme::Name::original;
    if (brightness.isVisible() != coloured)
    {
        brightness.setVisible (coloured);
        speed.setVisible (coloured);
        repaint();
    }
    brightness.show (theme::brightness());
    speed.show (theme::speed());
    for (auto* choice : { &quality, &sides, &mpe })
        choice->refresh();
}

void SettingsPanel::choose (theme::Name name)
{
    theme::choose (name);
    theme::save (theme::Setting::theme);
    refresh();
    repaint();
}

int SettingsPanel::rowAt (juce::Point<int> at) const
{
    for (int i = 0; i < theme::count; ++i)
        if (row (i).contains (at))
            return i;
    return -1;
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (const int i = rowAt (e.getPosition()); i >= 0)
        choose (theme::Name (i));
}

void SettingsPanel::mouseMove (const juce::MouseEvent& e)
{
    if (const int i = rowAt (e.getPosition()); i != hovered)
    {
        hovered = i;
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SettingsPanel::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void SettingsPanel::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setFillType (theme::surface (*this, area, look::panel, accent));
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (look::text);
    g.setFont (look::font (15.5f, true));
    g.drawText ("Settings", 16, 14, 120, 22, juce::Justification::centredLeft);
    g.setColour (look::quiet);
    g.setFont (look::font (13.0f, true));
    g.drawText ("Theme", 20, 52, 120, 20, juce::Justification::centredLeft);
    for (int i = 0; i < theme::count; ++i)
    {
        const auto cell = row (i).toFloat();
        const bool on = theme::Name (i) == theme::chosen();
        if (on || i == hovered)
        {
            g.setFillType (on ? theme::ink (*this, cell, accent, 0.15f + 0.08f * theme::strength()) : juce::FillType (juce::Colour (0xff1e1a22)));
            g.fillRoundedRectangle (cell.reduced (0.0f, 2.0f), 8.0f);
        }
        g.setColour (on || i == hovered ? look::text : look::text.withAlpha (0.78f));
        g.setFont (look::font (15.5f, on));
        g.drawText (theme::names[size_t (i)], cell.withTrimmedLeft (12.0f), juce::Justification::centredLeft);
        const auto strip = juce::Rectangle<float> (104.0f, 8.0f).withCentre ({ cell.getRight() - 64.0f, cell.getCentreY() });
        const auto colour = [&] (float t) { return theme::shade (theme::Name (i), { 1180.0f * t, 395.0f }, accent); };
        juce::ColourGradient gradient (colour (0.0f), strip.getX(), 0.0f, colour (1.0f), strip.getRight(), 0.0f, false);
        for (int k = 1; k < 12; ++k)
            gradient.addColour (double (k) / 12.0, colour (float (k) / 12.0f));
        g.setGradientFill (gradient);
        g.fillRoundedRectangle (strip, 4.0f);
    }
    g.setColour (look::quiet);
    g.setFont (look::font (13.0f));
    if (theme::chosen() == theme::Name::original)
        g.drawFittedText ("Each kind of sound has its own colour.", getLocalBounds().withTrimmedTop (334).reduced (20, 0).withHeight (20), juce::Justification::topLeft, 1, 1.0f);
    int y = 456;
    for (const auto* name : { "Studio HQ", "Compare", "MPE" })
    {
        g.drawText (name, 20, y, 64, 28, juce::Justification::centredLeft);
        y += 38;
    }
}
