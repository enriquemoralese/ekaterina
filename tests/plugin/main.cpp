#include "Editor.h"
#include "Processor.h"
#include "UserSounds.h"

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

void testCatalogue()
{
    Processor p;
    for (const auto* category : { "Keys", "Pads", "Bells" })
    {
        int count = 0;
        for (const auto& preset : p.presetList())
            count += preset.category == category ? 1 : 0;
        check (count == 10, "ten sounds in " + juce::String (category) + ": " + juce::String (count));
    }
    p.prepareToPlay (48000.0, 256);
    int ready = 0;
    for (const auto& preset : p.presetList())
    {
        p.choosePreset (preset.name);
        ready += waitFor (p, preset.name, 10000) ? 1 : 0;
    }
    check (ready == int (p.presetList().size()), "every sound loads: " + juce::String (ready));
}

void testOldProjectKeepsPresetEffects()
{
    Processor source;
    auto tree = source.state().copyState();
    tree.setProperty ("preset", "Ambient Piano", nullptr);
    tree.getChildWithProperty ("id", "release").setProperty ("value", "3.0", nullptr);
    for (const auto& d : ekaterina::parameterDescriptions)
        if (! juce::StringArray { "volume", "tone", "attack", "release", "dynamics", "bendRange" }.contains (d.id))
            tree.removeChild (tree.getChildWithProperty ("id", d.id), nullptr);
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), block);
    Processor p;
    p.prepareToPlay (48000.0, 256);
    restore (p, block);
    waitFor (p, "Ambient Piano", 20000);
    pump (p, 300);
    check (std::abs (parameterValue (p, "space") - 0.45f) < 1.0e-3f && std::abs (parameterValue (p, "release") - 3.0f) < 1.0e-3f,
           "a project saved before the effects page keeps its knobs and takes the new ones from its preset");
}

void testUserSounds()
{
    const auto folder = juce::File::createTempFile ("ekaterina");
    folder.createDirectory();
    const auto wavFile = folder.getChildFile ("zz test tone.wav");
    constexpr double rate = 44100.0;
    constexpr double hz = 311.1;
    juce::AudioBuffer<float> tone (1, int (rate * 1.5));
    for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample (0, i, 0.4f * float (std::sin (2.0 * M_PI * hz * i / rate) + 0.4 * std::sin (4.0 * M_PI * hz * i / rate)));
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wavFile);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }
    const auto textFile = folder.getChildFile ("not audio.wav");
    textFile.replaceWithText ("hello");
    check (usersounds::import (textFile).error.isNotEmpty(), "a file that is not audio is refused with a message");

    Processor p;
    p.prepareToPlay (rate, 256);
    waitFor (p, "Soft Piano", 20000);
    p.importSound (wavFile);
    juce::String made;
    for (int i = 0; i < 100 && made.isEmpty(); ++i)
    {
        pump (p, 50);
        if (p.presetName().startsWith ("zz test tone"))
            made = p.presetName();
    }
    check (made.isNotEmpty(), "a dropped sound becomes a preset and loads");
    const int programs = p.getNumPrograms();
    p.setCurrentProgram (p.getCurrentProgram());
    pump (p, 400);
    check (programs == 30 && p.presetName() == made && savedPreset (p) == made, "a host that echoes its program back does not replace the dropped sound");
    if (made.isNotEmpty())
    {
        check (usersounds::rootNote (made) == 63, "its pitch is detected: " + juce::String (usersounds::rootNote (made)));
        for (const auto& [id, value] : { std::pair<const char*, float> { "space", 0.0f }, { "dynamics", 0.0f } })
            p.state().getParameter (id)->setValueNotifyingHost (p.state().getParameter (id)->convertTo0to1 (value));
        const auto heard = [&p]
        {
            juce::AudioBuffer<float> buffer (2, 4096);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 69, juce::uint8 (100)), 0);
            std::vector<float> mono;
            for (int b = 0; b < 40; ++b)
            {
                p.processBlock (buffer, midi);
                midi.clear();
                for (int i = 0; i < 4096; ++i)
                    mono.push_back (buffer.getSample (0, i));
            }
            midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
            p.processBlock (buffer, midi);
            return std::pair { usersounds::detectPitch (mono, rate).hz, *std::max_element (mono.end() - 4096, mono.end()) };
        };
        const auto [pitch, late] = heard();
        check (std::abs (1200.0 * std::log2 (pitch / 440.0)) < 6.0, "it plays in tune, A4 at " + juce::String (pitch, 2) + " Hz");
        check (late > 0.02f, "a sustained sound keeps ringing past its original length");
        p.shiftRoot (made, 1);
        pump (p, 1500);
        const double moved = heard().first;
        check (std::abs (1200.0 * std::log2 (moved / 440.0) + 100.0) < 6.0, "moving the root note retunes it, now " + juce::String (moved, 2) + " Hz");
        p.choosePreset ("Soft Piano");
        waitFor (p, "Soft Piano", 10000);
        usersounds::folder().getChildFile (made + ".json").deleteFile();
        const auto again = usersounds::import (wavFile);
        check (again.name.isNotEmpty() && again.name != made, "a new import never writes into an old sound's folder");
        usersounds::folder().getChildFile (again.name + ".json").deleteFile();
        usersounds::folder().getChildFile (again.name).deleteRecursively();
        usersounds::folder().getChildFile (made + ".json").deleteFile();
        usersounds::folder().getChildFile (made).deleteRecursively();
    }
    folder.deleteRecursively();
}

void testFreshInstanceMatchesItsPreset()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    check (std::abs (parameterValue (p, "space") - 0.28f) < 1.0e-3f && std::abs (parameterValue (p, "spaceLength") - 3.8f) < 1.0e-2f,
           "a new instance opens with its preset's own space");
}

void testEditor()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    for (const double size : { 0.6, 1.0, 1.7 })
    {
        std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
        auto& editor = dynamic_cast<Editor&> (*made);
        editor.setSize (int (Editor::baseWidth * size), int (Editor::baseHeight * size));
        for (int i = 0; i < 6; ++i)
        {
            editor.show (Editor::View (i % 4));
            editor.tick (0.016f);
        }
        const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
        check (image.isValid() && image.getPixelAt (4, 4).getBrightness() < 0.2f, "the editor opens and draws at " + juce::String (size, 1) + "x");
    }
}

float loudness (Processor& p, int note, int blocks = 200, int skip = 100)
{
    juce::AudioBuffer<float> buffer (2, 256);
    double sum = 0.0;
    for (int i = 0; i < blocks; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, uint8_t (100)), 0);
        p.processBlock (buffer, midi);
        if (i >= skip)
            sum += std::pow (double (buffer.getRMSLevel (0, 0, 256)), 2.0);
    }
    juce::MidiBuffer off;
    off.addEvent (juce::MidiMessage::allSoundOff (1), 0);
    p.processBlock (buffer, off);
    return float (std::sqrt (sum / (blocks - skip)));
}

void testUndoAndSides()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Violet Analog");
    check (waitFor (p, "Violet Analog", 20000), "Violet Analog loads");
    pump (p, 200);
    const float before = p.knob ("drive");
    auto* drive = p.state().getParameter ("drive");
    drive->beginChangeGesture();
    drive->setValueNotifyingHost (0.9f);
    drive->endChangeGesture();
    pump (p, 60);
    check (p.canUndo(), "moving a knob can be undone");
    p.addRoute (ekaterina::Source::lfo1, ekaterina::targetPitch);
    pump (p, 60);
    check (p.routeFor (ekaterina::targetPitch, ekaterina::Source::lfo1) > 0, "a source dropped on a target makes a connection");
    p.undo();
    check (p.routeFor (ekaterina::targetPitch, ekaterina::Source::lfo1) == 0 && std::abs (p.knob ("drive") - 0.9f) < 1.0e-3f, "undo removes only the last step");
    p.undo();
    check (std::abs (p.knob ("drive") - before) < 1.0e-3f, "a second undo brings the knob back");
    p.redo();
    check (std::abs (p.knob ("drive") - 0.9f) < 1.0e-3f, "redo repeats the change");
    p.choosePreset ("Warm Pad");
    waitFor (p, "Warm Pad", 20000);
    pump (p, 200);
    p.undo();
    check (waitFor (p, "Violet Analog", 20000) && std::abs (p.knob ("drive") - 0.9f) < 1.0e-3f, "undo returns to the previous sound with its knobs");
    p.swapSides();
    p.setKnob ("echo", 0.77f);
    p.swapSides();
    check (std::abs (p.knob ("echo") - 0.77f) > 0.1f, "side A keeps its own settings");
    p.swapSides();
    check (std::abs (p.knob ("echo") - 0.77f) < 1.0e-3f, "side B keeps its own settings");
}

void testSaveBlendStudio()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Toronto Nights");
    waitFor (p, "Toronto Nights", 20000);
    pump (p, 200);
    p.setKnob ("space", 0.0f);
    const float alone = loudness (p, 60);
    p.setKnob ("studio", 1.0f);
    p.setKnob ("studioSource", 3.0f);
    pump (p, 1500);
    check (waitFor (p, "Toronto Nights", 5000) && loudness (p, 60) > 0.1f * alone, "the modelled strings load on demand and sound");
    p.choosePartner ("Ooh Choir");
    pump (p, 1200);
    p.setKnob ("studio", 0.0f);
    p.setKnob ("blend", 1.0f);
    const float together = loudness (p, 60);
    p.setKnob ("blend", 0.0f);
    loudness (p, 60);
    const float quiet = loudness (p, 60);
    check (together > 1.15f * quiet, "a blended sound is heard: " + juce::String (together, 4) + " against " + juce::String (quiet, 4));

    p.setKnob ("blend", 0.5f);
    p.setKnob ("filterMode", 1.0f);
    const auto name = p.saveSound ("Ekaterina test sound");
    check (name.isNotEmpty() && waitFor (p, name, 20000), "a sound can be saved and becomes the current one");
    Processor other;
    other.prepareToPlay (48000.0, 256);
    other.choosePreset (name);
    check (waitFor (other, name, 20000), "another instance finds the saved sound");
    pump (other, 300);
    check (std::abs (other.knob ("blend") - 0.5f) < 1.0e-3f && other.knob ("filterMode") > 0.5f && other.partnerName() == "Ooh Choir" && loudness (other, 60) > 0.001f,
           "the saved sound brings its knobs, its blend and its recording");
    check (p.saveSound (name) == name, "saving your own sound again replaces it");
    juce::MemoryBlock block;
    other.getStateInformation (block);
    Processor third;
    third.prepareToPlay (48000.0, 256);
    restore (third, block);
    check (waitFor (third, name, 20000) && third.partnerName() == "Ooh Choir", "a project remembers the blend");
    usersounds::folder().getChildFile (name + ".json").deleteFile();
    check (! p.deleteSound ("Warm Pad"), "shipped sounds cannot be deleted");
    const bool was = p.isFavorite ("Warm Pad");
    p.toggleFavorite ("Warm Pad");
    check (p.isFavorite ("Warm Pad") != was, "a sound can be kept in Saved");
    p.toggleFavorite ("Warm Pad");
}

void testSpaces()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Broken Music Box");
    waitFor (p, "Broken Music Box", 20000);
    pump (p, 200);
    p.setKnob ("echo", 0.0f);
    p.setKnob ("space", 0.0f);
    const auto tail = [&p]
    {
        juce::AudioBuffer<float> buffer (2, 256);
        loudness (p, 84, 40, 0);
        double sum = 0.0;
        for (int i = 0; i < 60; ++i)
        {
            juce::MidiBuffer none;
            p.processBlock (buffer, none);
            sum += buffer.getRMSLevel (0, 0, 256);
        }
        return sum;
    };
    const double dry = tail();
    p.setKnob ("space", 0.6f);
    for (int type = 1; type < Processor::mineSpace; ++type)
    {
        p.setKnob ("spaceType", float (type));
        pump (p, 500);
        const double wet = tail();
        check (wet > 1.5 * dry + 1.0e-3, "space " + p.state().getParameter ("spaceType")->getCurrentValueAsText() + " rings after the note: " + juce::String (wet, 3) + " against " + juce::String (dry, 3));
    }
    const auto clap = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Ekaterina test clap.wav");
    clap.deleteFile();
    {
        juce::AudioBuffer<float> sound (1, 48000);
        juce::Random random (3);
        for (int i = 0; i < 48000; ++i)
            sound.setSample (0, i, i < 9600 ? 0.0f : 0.8f * (2.0f * random.nextFloat() - 1.0f) * std::exp (-float (i - 9600) / 8000.0f));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (clap);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (sound, 0, 48000);
    }
    p.importSpace (clap);
    pump (p, 1200);
    check (juce::roundToInt (p.knob ("spaceType")) == Processor::mineSpace && p.spaceName().startsWith ("Ekaterina test clap"), "a recorded clap becomes the space");
    check (tail() > 1.5 * dry + 1.0e-3, "the recorded space rings");
    usersounds::spacesFolder().getChildFile (p.spaceName() + ".wav").deleteFile();
    clap.deleteFile();
}

void testStudioQuality()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Warm Pad");
    waitFor (p, "Warm Pad", 20000);
    pump (p, 200);
    const float normal = loudness (p, 60, 400, 250);
    p.setQuality (Processor::Quality::studioExport);
    check (p.getLatencySamples() == 0, "studio quality on export costs nothing while playing");
    p.setQuality (Processor::Quality::studioAlways);
    check (p.getLatencySamples() == ekaterina::Decimator::latency, "studio quality reports its delay to the host");
    const float better = loudness (p, 60, 400, 250);
    check (std::abs (juce::Decibels::gainToDecibels (better / normal)) < 2.0f, "studio quality keeps the level: " + juce::String (juce::Decibels::gainToDecibels (better / normal), 2) + " dB");
    p.setNonRealtime (true);
    p.setQuality (Processor::Quality::studioExport);
    check (p.getLatencySamples() == ekaterina::Decimator::latency, "an export with studio quality chosen uses it");
}

void testProjectsAndSaving()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Warm Pad");
    waitFor (p, "Warm Pad", 20000);
    pump (p, 200);
    p.setKnob ("attack", 400.0f);
    p.setKnob ("release", 6.0f);
    p.setKnob ("space", 0.0f);
    const auto onset = [] (Processor& x)
    {
        double sum = 0.0;
        for (int i = 0; i < 10; ++i)
        {
            const float level = loudness (x, 60, 150, 0);
            sum += std::pow (double (level), 2.0);
        }
        return juce::Decibels::gainToDecibels (float (std::sqrt (sum / 10.0)));
    };
    const float before = onset (p);
    const auto saved = p.saveSound ("~Ekaterina test pad");
    check (saved == "Ekaterina test pad" && waitFor (p, saved, 20000), "a name that starts with a tilde is cleaned and saved: " + saved);
    pump (p, 200);
    const float after = onset (p);
    check (std::abs (after - before) < 3.0f, "saving a moved attack keeps the sound: " + juce::String (before, 1) + " and " + juce::String (after, 1) + " dB");
    const auto again = p.saveSound (saved);
    waitFor (p, again, 20000);
    pump (p, 200);
    check (again == saved && std::abs (onset (p) - before) < 3.0f, "saving it a second time keeps it too");
    usersounds::folder().getChildFile (saved + ".json").deleteFile();

    p.choosePreset ("Glass Pad");
    waitFor (p, "Glass Pad", 20000);
    pump (p, 200);
    p.setKnob ("drive", 0.6f);
    p.setQuality (Processor::Quality::studioAlways);
    juce::MemoryBlock block;
    p.getStateInformation (block);
    Processor fresh;
    fresh.prepareToPlay (48000.0, 256);
    waitFor (fresh, Processor::defaultPreset, 20000);
    pump (fresh, 200);
    restore (fresh, block);
    waitFor (fresh, "Glass Pad", 20000);
    pump (fresh, 200);
    check (fresh.getLatencySamples() == ekaterina::Decimator::latency, "a project restored while running gets its studio quality");
    check (! fresh.canUndo(), "opening a project starts a new history");
    auto* tone = fresh.state().getParameter ("tone");
    tone->beginChangeGesture();
    tone->setValueNotifyingHost (0.3f);
    tone->endChangeGesture();
    pump (fresh, 60);
    fresh.undo();
    pump (fresh, 200);
    check (fresh.presetName() == "Glass Pad" && std::abs (fresh.knob ("drive") - 0.6f) < 1.0e-3f && fresh.state().getParameter ("tone")->getValue() > 0.31f,
           "undo after opening a project takes back only the last knob");
}

void testBlendControllers()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Broken Music Box");
    waitFor (p, "Broken Music Box", 20000);
    pump (p, 200);
    p.setKnob ("space", 0.0f);
    p.setKnob ("echo", 0.0f);
    p.setKnob ("blend", 1.0f);
    const auto send = [&p] (const juce::MidiMessage& m)
    {
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        midi.addEvent (m, 0);
        p.processBlock (buffer, midi);
    };
    p.choosePartner ("Vesper Organ");
    pump (p, 1200);
    send (juce::MidiMessage::controllerEvent (1, 64, 127));
    p.choosePartner ({});
    pump (p, 1200);
    send (juce::MidiMessage::controllerEvent (1, 64, 0));
    p.choosePartner ("Vesper Organ");
    pump (p, 1200);
    send (juce::MidiMessage::noteOn (1, 60, uint8_t (100)));
    pump (p, 200);
    send (juce::MidiMessage::noteOff (1, 60));
    juce::AudioBuffer<float> buffer (2, 256);
    for (int i = 0; i < 3000; ++i)
    {
        juce::MidiBuffer none;
        p.processBlock (buffer, none);
    }
    check (buffer.getMagnitude (0, 256) < 1.0e-4f, "a pedal lifted while the blend was away leaves no note hanging: " + juce::String (buffer.getMagnitude (0, 256), 6));
}

void testFavoritesTogether()
{
    Processor a;
    Processor b;
    const bool warm = a.isFavorite ("Warm Pad");
    const bool glass = a.isFavorite ("Glass Pad");
    a.toggleFavorite ("Warm Pad");
    b.toggleFavorite ("Glass Pad");
    Processor c;
    check (c.isFavorite ("Warm Pad") != warm && c.isFavorite ("Glass Pad") != glass, "two open instances keep each other's saved sounds");
    c.toggleFavorite ("Warm Pad");
    c.toggleFavorite ("Glass Pad");
}

juce::File writeTone (const juce::String& name, double hz)
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name + ".wav");
    file.deleteFile();
    juce::AudioBuffer<float> sound (1, 48000);
    for (int i = 0; i < 48000; ++i)
        sound.setSample (0, i, 0.5f * float (std::sin (2.0 * M_PI * hz * i / 48000.0) + 0.4 * std::sin (4.0 * M_PI * hz * i / 48000.0)) * std::exp (-float (i) / 24000.0f));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
    writer->writeFromAudioSampleBuffer (sound, 0, 48000);
    return file;
}

void testSavedSoundsLifecycle()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, Processor::defaultPreset, 20000);
    pump (p, 200);
    p.setKnob ("drive", 0.4f);
    const auto name = p.saveSound ("Ekaterina test gone");
    waitFor (p, name, 20000);
    pump (p, 200);
    p.undo();
    check (waitFor (p, Processor::defaultPreset, 20000) && std::abs (p.knob ("drive") - 0.4f) < 1.0e-3f, "one undo after saving goes back to the sound before, with its knobs");
    p.redo();
    waitFor (p, name, 20000);
    pump (p, 200);
    p.swapSides();
    usersounds::folder().getChildFile (name + ".json").deleteFile();
    p.forgetSound (name);
    waitFor (p, Processor::defaultPreset, 20000);
    pump (p, 300);
    while (p.canUndo())
    {
        p.undo();
        pump (p, 100);
    }
    p.swapSides();
    pump (p, 300);
    check (p.presetName() == Processor::defaultPreset && p.activePreset() != nullptr && ! p.loadStatus().startsWith ("Error"), "undo and A/B never return to a deleted sound: " + p.loadStatus());

    const auto file = writeTone ("Ekaterina test tone", 220.0);
    p.importSound (file);
    const auto limit = juce::Time::getMillisecondCounter() + 10000;
    while (! p.presetName().startsWith ("Ekaterina test tone") && juce::Time::getMillisecondCounter() < limit)
        pump (p, 50);
    const auto original = p.presetName();
    const int root = usersounds::rootNote (original);
    const auto copy = p.saveSound ("Ekaterina test copy");
    check (waitFor (p, copy, 20000) && p.hasRoot (copy) && usersounds::rootNote (copy) == root, "a copy of a recording keeps its root");
    p.shiftRoot (copy, 1);
    check (usersounds::rootNote (copy) == root + 1 && usersounds::rootNote (original) == root, "moving the root of a copy leaves the original alone");
    pump (p, 200);
    for (const auto& n : { original, copy })
        if (n.startsWith ("Ekaterina test"))
        {
            usersounds::folder().getChildFile (n + ".json").deleteFile();
            usersounds::folder().getChildFile (n).deleteRecursively();
        }
    file.deleteFile();
}

void testBlendKeepsItsSpace()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Broken Music Box");
    waitFor (p, "Broken Music Box", 20000);
    pump (p, 200);
    std::array<float, 2> tails {};
    std::array<juce::String, 2> names;
    for (size_t i = 0; i < 2; ++i)
    {
        p.setKnob ("echo", 0.0f);
        p.setKnob ("space", 0.8f);
        p.setKnob ("spaceType", i == 0 ? 2.0f : 4.0f);
        names[i] = p.saveSound ("Ekaterina test space " + juce::String (int (i)));
        waitFor (p, names[i], 20000);
        pump (p, 100);
    }
    p.setKnob ("space", 0.0f);
    p.setKnob ("spaceType", 0.0f);
    p.setKnob ("blend", 1.0f);
    for (size_t i = 0; i < 2; ++i)
    {
        p.choosePartner (names[i]);
        pump (p, 1500);
        juce::AudioBuffer<float> buffer (2, 256);
        double sum = 0.0;
        for (int block = 0; block < 420; ++block)
        {
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 72, uint8_t (100)), 0);
            if (block == 20)
                midi.addEvent (juce::MidiMessage::noteOff (1, 72), 0);
            p.processBlock (buffer, midi);
            if (block >= 320)
                sum += buffer.getRMSLevel (0, 0, 256);
        }
        tails[i] = float (sum);
    }
    check (tails[1] > 3.0f * tails[0], "the blended sound keeps its own space: cathedral " + juce::String (tails[1], 4) + " against room " + juce::String (tails[0], 4));
    for (const auto& n : names)
        usersounds::folder().getChildFile (n + ".json").deleteFile();
}

template <typename T>
void collect (juce::Component& root, std::vector<T*>& found)
{
    for (auto* child : root.getChildren())
    {
        if (auto* match = dynamic_cast<T*> (child))
            found.push_back (match);
        collect (*child, found);
    }
}

void testComputerKeyboard()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    std::vector<juce::TextEditor*> fields;
    std::vector<Keyboard*> keyboards;
    collect (*editor, fields);
    collect (*editor, keyboards);
    const auto resting = [&editor] { return editor->createKeyboardFocusTraverser()->getDefaultComponent (editor.get()); };
    check (fields.size() >= 2 && keyboards.size() == 1 && resting() == nullptr, "nothing in the window takes the computer keyboard away from the host");
    auto* field = dynamic_cast<TypingField*> (fields.front());
    check (field != nullptr, "the search box is one that gives the keyboard back");
    if (field == nullptr)
        return;
    field->beginTyping();
    const bool typing = field->getWantsKeyboardFocus();
    field->endTyping();
    check (typing && ! field->getWantsKeyboardFocus() && resting() == nullptr, "the search box holds the keyboard only while typing");
    keyboards.front()->playFromComputerKeys();
    check (resting() == keyboards.front(), "in the standalone app the computer keys go to the piano");
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String part = argc > 1 ? argv[1] : "all";
    if (part == "studio" || part == "all")
    {
        testUndoAndSides();
        testSaveBlendStudio();
        testSpaces();
        testStudioQuality();
    }
    if (part == "projects" || part == "all")
    {
        testProjectsAndSaving();
        testBlendControllers();
        testFavoritesTogether();
        testSavedSoundsLifecycle();
        testBlendKeepsItsSpace();
    }
    if (part == "new" || part == "all")
    {
        testCatalogue();
        testOldProjectKeepsPresetEffects();
        testUserSounds();
        testFreshInstanceMatchesItsPreset();
        testEditor();
        testComputerKeyboard();
    }
    if (part == "new" || part == "studio" || part == "projects")
    {
        std::printf ("\n%s: %d failures\n", failures == 0 ? "OK" : "FAILURES", failures);
        return failures == 0 ? 0 : 1;
    }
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
    check (p.getProgramName (0) != "Ambient Piano" && waitFor (p, "Ambient Piano", 20000, true), "rapid program changes settle on the last request");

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
