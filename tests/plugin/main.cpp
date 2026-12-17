#include "Processor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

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

juce::MemoryBlock stateWith (const juce::String& preset, const juce::String& release)
{
    Processor source;
    auto tree = source.state().copyState();
    tree.setProperty ("preset", preset, nullptr);
    tree.getChildWithProperty ("id", "release").setProperty ("value", release, nullptr);
    juce::MemoryBlock block;
    if (auto xml = tree.createXml())
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
    return block;
}

juce::String savedPreset (Processor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), int (block.getSize()));
    return xml != nullptr ? xml->getStringAttribute ("preset") : juce::String();
}

void restore (Processor& p, const juce::MemoryBlock& block)
{
    p.setStateInformation (block.getData(), int (block.getSize()));
}

int programIndex (Processor& p, const juce::String& name)
{
    for (int i = 0; i < p.getNumPrograms(); ++i)
        if (p.getProgramName (i) == name)
            return i;
    return -1;
}

void testRestoreRaces()
{
    const auto ambient = stateWith ("Ambient Piano", "3.0");
    const auto soft = stateWith ("Soft Piano", "3.0");
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        restore (p, ambient);
        check (savedPreset (p) == "Ambient Piano", "saving before the load finishes keeps the requested preset");
        check (p.getCurrentProgram() == programIndex (p, "Ambient Piano"), "the host sees the requested program while it loads");
        p.setCurrentProgram (programIndex (p, "Ambient Piano"));
        waitFor (p, "Ambient Piano", 20000);
        pump (p, 300);
        check (std::abs (parameterValue (p, "release") - 3.0f) < 1.0e-3f, "a host that reselects the restored program does not overwrite the project's knobs");
        restore (p, soft);
        restore (p, ambient);
        pump (p, 1500);
        check (p.presetName() == "Ambient Piano" && savedPreset (p) == "Ambient Piano", "two quick restores end on the last one");
    }
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        waitFor (p, "Soft Piano", 20000);
        p.setCurrentProgram (programIndex (p, "Ambient Piano"));
        juce::Thread::sleep (1200);
        restore (p, ambient);
        pump (p, 600);
        check (std::abs (parameterValue (p, "release") - 3.0f) < 1.0e-3f, "a restore wins over preset knobs still waiting to be applied");
    }
}

void testBadState()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    const auto presets = ekaterina::installedDataFolder().getChildFile ("Presets");
    restore (p, stateWith ("../Presets/Ambient Piano", "1.0"));
    pump (p, 500);
    check (p.presetName() == "Soft Piano", "a preset name with a relative path is ignored");
    restore (p, stateWith (presets.getChildFile ("Ambient Piano").getFullPathName(), "1.0"));
    pump (p, 500);
    check (p.presetName() == "Soft Piano", "a preset name with an absolute path is ignored");

    restore (p, stateWith ("Soft Piano", "nan"));
    check (std::isfinite (parameterValue (p, "release")), "a NaN knob value in a project is replaced");
    for (const auto& d : ekaterina::parameterDescriptions)
        p.state().getParameter (d.id)->setValueNotifyingHost (std::numeric_limits<float>::quiet_NaN());
    juce::AudioBuffer<float> buffer (2, 256);
    bool finite = true;
    for (int block = 0; block < 400; ++block)
    {
        juce::MidiBuffer midi;
        if (block == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, uint8_t (100)), 0);
        p.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 256; ++i)
                finite = finite && std::isfinite (buffer.getSample (c, i));
    }
    check (finite, "NaN automation on every knob never reaches the audio");
}

float levelAfterFlood (bool release)
{
    Processor p;
    p.prepareToPlay (48000.0, 4096);
    waitFor (p, "Soft Piano", 20000);
    p.state().getParameter ("release")->setValueNotifyingHost (0.0f);
    juce::AudioBuffer<float> buffer (2, 4096);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, uint8_t (100)), 0);
    p.processBlock (buffer, midi);
    midi.clear();
    for (int i = 0; i < 6000; ++i)
        midi.addEvent (juce::MidiMessage::pitchWheel (1, 8192 + i % 7), i % 4000);
    if (release)
        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 4095);
    p.processBlock (buffer, midi);
    for (int block = 0; block < 60; ++block)
    {
        midi.clear();
        p.processBlock (buffer, midi);
    }
    return buffer.getMagnitude (0, 4096);
}

void testEventFlood()
{
    check (levelAfterFlood (true) < 0.2f * levelAfterFlood (false), "a note-off after thousands of bend events is never dropped");
}

void testSharedDecode()
{
    const auto map = ekaterina::installedDataFolder().getChildFile ("Samples/accurate_ms/map.json");
    const int before = ekaterina::decodedSampleSets();
    std::vector<ekaterina::SampleLoadResult> results (6);
    std::vector<std::thread> threads;
    for (auto& r : results)
        threads.emplace_back ([&r, &map] { r = ekaterina::acquireSharedSamples (map, ekaterina::SampleFormat::int16); });
    for (auto& t : threads)
        t.join();
    bool same = results[0].samples != nullptr;
    for (const auto& r : results)
        same = same && r.samples == results[0].samples;
    check (same && ekaterina::decodedSampleSets() - before == 1, "six instances opening together decode the samples once");
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    testSharedDecode();
    testRestoreRaces();
    testBadState();
    testEventFlood();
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

    p.setCurrentProgram (programIndex (p, "Soft Piano"));
    waitFor (p, "Soft Piano", 20000, true);
    pump (p, 300, true);
    check (std::abs (parameterValue (p, "release") - ekaterina::Parameters::releaseRange.defaultValue) < 1.0e-3f, "going back to a preset without knob values restores the defaults");
    p.setCurrentProgram (ambient);
    waitFor (p, "Ambient Piano", 20000, true);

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
