#include "Processor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdio>

namespace
{
int failures = 0;

void check (bool condition, const juce::String& description)
{
    std::printf ("%s  %s\n", condition ? "PASS" : "FAIL", description.toRawUTF8());
    if (! condition)
        ++failures;
}

void pump (Processor& p, int milliseconds, bool playNotes = false)
{
    juce::AudioBuffer<float> buffer (2, 256);
    const auto end = juce::Time::getMillisecondCounter() + juce::uint32 (milliseconds);
    int block = 0;
    while (juce::Time::getMillisecondCounter() < end)
    {
        juce::MidiBuffer midi;
        if (playNotes && block % 40 == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60 + (block / 40) % 12, uint8_t (90)), 0);
        if (playNotes && block % 40 == 20)
            midi.addEvent (juce::MidiMessage::noteOff (1, 60 + (block / 40) % 12), 0);
        p.processBlock (buffer, midi);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
        ++block;
    }
}

bool waitFor (Processor& p, const juce::String& name, int milliseconds, bool playNotes = false)
{
    const auto end = juce::Time::getMillisecondCounter() + juce::uint32 (milliseconds);
    while (juce::Time::getMillisecondCounter() < end)
    {
        pump (p, 50, playNotes);
        if (p.presetName() == name && p.loadStatus().startsWith ("Ready"))
            return true;
    }
    return false;
}

float parameterValue (Processor& p, const char* id)
{
    return p.state().getRawParameterValue (id)->load();
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    Processor p;
    p.prepareToPlay (48000.0, 256);
    check (waitFor (p, "Soft Piano", 20000), "the default preset Soft Piano loads");
    check (p.getNumPrograms() >= 2, "installed presets are offered to the host as programs: " + juce::String (p.getNumPrograms()));

    int ambient = -1;
    for (int i = 0; i < p.getNumPrograms(); ++i)
        if (p.getProgramName (i) == "Ambient Piano")
            ambient = i;
    check (ambient >= 0, "Ambient Piano is one of the programs");

    p.setCurrentProgram (ambient);
    check (waitFor (p, "Ambient Piano", 20000, true), "switching program while notes play loads Ambient Piano");
    pump (p, 300, true);
    check (std::abs (parameterValue (p, "release") - 1.5f) < 1.0e-3f, "choosing a preset applies its parameters (release 1.5 s)");
    check (p.getCurrentProgram() == ambient, "the host sees the new current program");
    pump (p, 800, true);
    check (p.retiredPrograms() == 0, "the previous program is released once the audio thread no longer uses it");

    for (int i = 0; i < 6; ++i)
        p.setCurrentProgram (i % 2 == 0 ? 0 : ambient);
    check (waitFor (p, p.getProgramName (0), 20000, true), "rapid program changes settle on the last request");

    p.setCurrentProgram (ambient);
    waitFor (p, "Ambient Piano", 20000, true);
    if (auto* release = p.state().getParameter ("release"))
        release->setValueNotifyingHost (release->convertTo0to1 (3.0f));
    juce::MemoryBlock saved;
    p.getStateInformation (saved);

    Processor restored;
    restored.prepareToPlay (48000.0, 256);
    restored.setStateInformation (saved.getData(), int (saved.getSize()));
    check (waitFor (restored, "Ambient Piano", 20000), "a saved project restores its preset");
    pump (restored, 300);
    check (std::abs (parameterValue (restored, "release") - 3.0f) < 1.0e-3f, "a saved project keeps its own knob values instead of the preset's");

    std::printf ("\n%s: %d failures\n", failures == 0 ? "OK" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
