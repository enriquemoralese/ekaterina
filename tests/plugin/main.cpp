#include "Eclipse.h"
#include "Editor.h"
#include "EqPage.h"
#include "LfoEditor.h"
#include "Processor.h"
#include "UserSounds.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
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
    for (const auto& d : ekaterina::moveDescriptions)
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

const std::vector<std::pair<juce::String, int>> familySizes { { "Keys", 27 }, { "Pads", 30 }, { "Bells", 29 }, { "Synths", 30 }, { "Bass", 5 }, { "Duets", 60 } };
const int shippedSounds = std::accumulate (familySizes.begin(), familySizes.end(), 0, [] (int sum, const auto& family) { return sum + family.second; });

void testCatalogue()
{
    Processor p;
    for (const auto& [category, expected] : familySizes)
    {
        int count = 0;
        for (const auto& preset : p.presetList())
            count += preset.category == category ? 1 : 0;
        check (count == expected, juce::String (expected) + " sounds in " + category + ": " + juce::String (count));
    }
    p.prepareToPlay (48000.0, 256);
    int ready = 0;
    bool pairs = true;
    for (const auto& preset : p.presetList())
    {
        p.choosePreset (preset.name);
        ready += waitFor (p, preset.name, 10000) ? 1 : 0;
        if (preset.category == "Duets")
            pairs = pairs && p.partnerName().isNotEmpty() && p.partnerName() != preset.name && ! Processor::canBeSecond (preset);
    }
    check (pairs, "every duet brings its second sound and is not offered as one");
    check (ready == int (p.presetList().size()), "every sound loads: " + juce::String (ready));
}

/** Songs from before the recipes name their sound and nothing else, so a sound that left the browser has to stay installed. */
void testRetiredSoundsStillOpen()
{
    Processor source;
    for (const auto* name : { "Dust Sampler", "Smoked Wurli", "Worn Cassette", "Lost Signal" })
    {
        auto tree = source.state().copyState();
        tree.setProperty ("preset", name, nullptr);
        for (const auto* later : { "recipe", "blendRecipe" })
            tree.removeProperty (later, nullptr);
        for (const auto& d : ekaterina::parameterDescriptions)
            if (! juce::StringArray { "volume", "tone", "attack", "release", "dynamics", "bendRange" }.contains (d.id))
                tree.removeChild (tree.getChildWithProperty ("id", d.id), nullptr);
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), block);
        Processor p;
        const bool listed = std::any_of (p.presetList().begin(), p.presetList().end(), [name] (const Processor::Preset& preset) { return preset.name == name; });
        p.prepareToPlay (48000.0, 256);
        restore (p, block);
        const bool loaded = waitFor (p, name, 10000);
        pump (p, 100);
        const auto preset = juce::JSON::parse (ekaterina::installedDataFolder().getChildFile ("Presets").getChildFile (juce::String (name) + ".json").loadFileAsString());
        const bool keepsEffects = std::abs (parameterValue (p, "space") - float (preset["parameters"]["space"])) < 1.0e-3f && std::abs (parameterValue (p, "lofi") - float (preset["parameters"]["lofi"])) < 1.0e-3f;
        p.setCurrentProgram (p.getCurrentProgram());
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, uint8_t (100)), 0);
        float loudest = 0.0f;
        for (int i = 0; i < 100; ++i)
        {
            p.processBlock (buffer, midi);
            midi.clear();
            loudest = std::max (loudest, buffer.getMagnitude (0, 256));
        }
        check (! listed && programIndex (p, name) < 0 && loaded && keepsEffects && loudest > 0.01f && p.presetName() == name,
               juce::String (name) + " is out of the browser and the host's list, and an old song still opens and plays it");
        p.choosePartner (name);
        check (p.partnerName() == name, juce::String (name) + " still blends into another sound");
        const auto kept = p.saveSound ("Kept " + juce::String (name));
        const auto& list = p.presetList();
        check (kept.isNotEmpty() && std::any_of (list.begin(), list.end(), [&kept] (const Processor::Preset& preset) { return preset.name == kept && preset.category == "Mine"; }), "a sound saved from it shows in Mine");
        p.deleteSound (kept);
    }
}

void testBrowserTabs()
{
    Processor p;
    Browser browser (p);
    browser.setSize (264, 600);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    juce::StringArray opened;
    bool apart = true;
    bool fits = true;
    for (int i = 0; i < Browser::tabs().size(); ++i)
    {
        const auto cell = browser.tabCell (i);
        fits = fits && browser.getLocalBounds().contains (cell) && juce::GlyphArrangement::getStringWidth (look::font (15.0f, true), Browser::tabs()[i]) < float (cell.getWidth());
        for (int j = 0; j < i; ++j)
            apart = apart && ! cell.intersects (browser.tabCell (j));
        const auto at = cell.getCentre().toFloat();
        browser.mouseDown ({ source, at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &browser, &browser, juce::Time(), at, juce::Time(), 1, false });
        opened.add (browser.shownCategory());
    }
    check (opened == juce::StringArray { "Keys", "Pads", "Bells", "Synths", "Bass", "Duets", "Mine", "Saved" }, "each tab opens its own list: " + opened.joinIntoString (", "));
    check (apart && fits, "the eight words fit at their usual size without touching");
}

/** The renderer and the plugin share the code that joins two sounds; here the plugin plays the same pair and has to land on the same level. */
void testBlendSoundsLikeItsParts()
{
    const auto level = [] (Processor& p)
    {
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        for (const int note : { 57, 64, 72 })
            midi.addEvent (juce::MidiMessage::noteOn (1, note, uint8_t (90)), 0);
        double sum = 0.0;
        for (int i = 0; i < 560; ++i)
        {
            p.processBlock (buffer, midi);
            midi.clear();
            sum += std::pow (buffer.getRMSLevel (0, 0, 256), 2.0) + std::pow (buffer.getRMSLevel (1, 0, 256), 2.0);
        }
        return sum / 1120.0;
    };
    const auto play = [&level] (const juce::String& name, const juce::String& partner, float dynamics)
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        p.choosePreset (name);
        waitFor (p, name, 20000);
        if (partner.isNotEmpty())
            p.choosePartner (partner);
        p.setKnob ("dynamics", dynamics);
        pump (p, 700);
        return level (p);
    };
    const double both = play ("Soft Piano", "Slow Strings", 0.5f);
    const double sum = play ("Soft Piano", {}, 0.5f) + 0.49 * play ("Slow Strings", {}, 0.5f);
    check (std::abs (10.0 * std::log10 (both / sum)) < 0.8, "a blend is the first sound plus the second at 0.7: " + juce::String (10.0 * std::log10 (both / sum), 2) + " dB away");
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
    check (programs == shippedSounds && p.presetName() == made && savedPreset (p) == made, "a host that echoes its program back does not replace the dropped sound");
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
            editor.show (Editor::View (i % 5));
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

Knob* firstKnob (juce::Component& parent, const juce::String& name)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* knob = dynamic_cast<Knob*> (child); knob != nullptr && knob->getNumChildComponents() > 0 && knob->getChildComponent (0)->getTitle() == name)
            return knob;
        if (auto* found = firstKnob (*child, name))
            return found;
    }
    return nullptr;
}

double difference (const juce::Image& a, const juce::Image& b);

template <typename T>
void gather (juce::Component& parent, std::vector<T*>& found)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* one = dynamic_cast<T*> (child))
            found.push_back (one);
        gather (*child, found);
    }
}

void testSimpleWindow()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    std::vector<SourceChip*> chips;
    gather (editor, chips);
    check (chips.size() == 2, "only the two LFOs wait to be dragged");

    editor.show (Editor::View::effects);
    std::vector<EffectModule*> modules;
    gather (editor, modules);
    auto& half = *modules.front();
    const auto press = [] (EffectModule& module, float x, float y)
    {
        const auto now = juce::Time::getCurrentTime();
        module.mouseUp ({ juce::Desktop::getInstance().getMainMouseSource(), { x, y }, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &module, &module, now, { x, y }, now, 1, false });
    };
    const auto corner = [] (EffectModule& module)
    {
        return module.createComponentSnapshot ({ module.getWidth() - 36, 2, 34, 36 }, true, 2.0f);
    };
    const auto alike = [] (const juce::Image& a, const juce::Image& b)
    {
        int worst = 0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
            {
                const auto p1 = a.getPixelAt (x, y);
                const auto p2 = b.getPixelAt (x, y);
                worst = std::max ({ worst, std::abs (p1.getRed() - p2.getRed()), std::abs (p1.getGreen() - p2.getGreen()), std::abs (p1.getBlue() - p2.getBlue()) });
            }
        return worst < 24;
    };
    const std::array<const char*, 8> amounts { "halfTime", "drive", "lofi", "tape", "chorus", "echo", "space", "pump" };
    for (const auto* id : amounts)
        p.setKnob (id, 0.0f);
    std::array<juce::Image, 2> model { corner (*modules[1]), {} };
    press (*modules[1], float (modules[1]->getWidth()) - 21.0f, 21.0f);
    model[1] = corner (*modules[1]);
    check (! alike (model[0], model[1]), "the button of an effect lights up");
    p.setKnob ("drive", 0.0f);
    for (size_t i = 0; i < amounts.size(); ++i)
    {
        auto& module = *modules[i];
        const float right = float (module.getWidth()) - 21.0f;
        const bool off = alike (corner (module), model[0]);
        press (module, right, 60.0f);
        const bool still = p.knob (amounts[i]) < 0.01f;
        press (module, right, 21.0f);
        const bool on = p.knob (amounts[i]) > 0.01f && alike (corner (module), model[1]);
        press (module, right, 21.0f);
        check (off && still && on && p.knob (amounts[i]) < 0.01f, juce::String (amounts[i]) + " turns on and off with the same button as every effect");
        for (auto* child : module.getChildren())
            check (dynamic_cast<Knob*> (child) != nullptr || dynamic_cast<ChoiceButton*> (child) != nullptr, juce::String (amounts[i]) + " is made of the same knobs and menus as every effect");
    }
    p.setKnob ("halfTime", 0.0f);
    const auto click = [&] (float x, float y) { press (half, x, y); };
    click (130.0f, 20.0f);
    check (p.knob ("halfTime") > 0.99f, "one click turns half-time fully on");
    p.setKnob ("halfTime", 0.6f);
    click (300.0f, 20.0f);
    check (p.knob ("halfTime") < 0.01f, "another click turns it off");
    click (130.0f, 20.0f);
    check (std::abs (p.knob ("halfTime") - 0.6f) < 0.01f, "it comes back with the mix it had");
    p.setKnob ("halfTime", 0.0f);

    editor.show (Editor::View::motion);
    const auto rows = [&editor]
    {
        editor.tick (0.016f);
        std::vector<TextButton*> buttons;
        gather (editor, buttons);
        return std::count_if (buttons.begin(), buttons.end(), [] (auto* b) { return b->getTitle() == "Remove this connection" && b->isVisible(); });
    };
    check (rows() == 4, "Motion shows the three connections in use and an empty line: " + juce::String (int (rows())));
    p.addRoute (ekaterina::Source::macro2, 6);
    check (rows() == 5 && p.movedBy (6).contains ("Macro 2"), "a song that used a macro still shows it");
    check (! isEverydaySource (p, ekaterina::Source::macro2) && isEverydaySource (p, ekaterina::Source::lfo1), "macros are no longer offered");
    for (int i = 0; i < 12; ++i)
        p.addRoute (ekaterina::Source::velocity, size_t (7 + i));
    check (rows() == 12, "all twelve fit when they are in use");
    const auto places = [&editor]
    {
        editor.tick (0.016f);
        std::vector<TextButton*> buttons;
        gather (editor, buttons);
        std::vector<juce::Rectangle<int>> all;
        for (auto* b : buttons)
            if (b->getTitle() == "Remove this connection")
                all.push_back (b->isVisible() ? b->getBounds() : juce::Rectangle<int>());
        return all;
    };
    const auto full = places();
    p.setKnob ("mod5Source", 0.0f);
    p.setKnob ("mod5Target", 0.0f);
    const auto emptied = places();
    p.setKnob ("mod5Source", 1.0f);
    check (emptied == full && places() == full, "a line stays where it is while it is emptied and filled again");

    auto& chip = *chips.front();
    const auto plain = chip.createComponentSnapshot (chip.getLocalBounds());
    p.setWave (0, { 0, { { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } });
    editor.tick (0.016f);
    check (difference (plain, chip.createComponentSnapshot (chip.getLocalBounds())) > 0.0, "the LFO to drag shows the wave drawn by hand");
}

void testEqPage()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    Editor editor (p);
    editor.show (Editor::View::play);
    pump (p, 50, true);
    check (p.scope().written() == 0, "nothing is collected for the spectrum while its page is closed");
    editor.show (Editor::View::eq);
    pump (p, 100, true);
    check (p.scope().written() > 0, "the open page follows the sound");

    std::vector<EqGraph*> graphs;
    gather (editor, graphs);
    std::vector<EqPanel*> panels;
    gather (editor, panels);
    std::vector<EffectModule*> modules;
    gather (editor, modules);
    check (graphs.size() == 1 && panels.size() == 1 && ! modules.empty(), "the EQ has its own page");
    if (graphs.empty() || panels.empty() || modules.empty())
        return;
    auto& graph = *graphs.front();
    auto& panel = *panels.front();
    const auto event = [] (juce::Component& c, juce::Point<float> at, juce::Point<float> from, int clicks = 1, int keys = 0)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | keys), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, at != from };
    };
    const auto drag = [&] (juce::Point<float> from, juce::Point<float> to, int keys = 0)
    {
        graph.mouseDown (event (graph, from, from, 1, keys));
        graph.mouseDrag (event (graph, from + 0.5f * (to - from), from, 1, keys));
        graph.mouseDrag (event (graph, to, from, 1, keys));
        graph.mouseUp (event (graph, to, from, 1, keys));
        pump (p, 60);
    };
    const auto twice = [&] (juce::Point<float> at) { graph.mouseDoubleClick (event (graph, at, at, 2)); pump (p, 60); };

    const auto corner = [] (juce::Component& c) { return c.createComponentSnapshot ({ c.getWidth() - 36, 2, 34, 36 }, true, 2.0f); };
    for (const float state : { 0.0f, 1.0f })
    {
        p.setKnob ("eq", state);
        p.setKnob ("drive", state);
        editor.tick (0.016f);
        check (difference (corner (panel), corner (*modules[1])) < 1.0, state > 0.5f ? "lit, its power button is the one of every effect" : "off, its power button is the one of every effect");
    }
    p.setKnob ("drive", 0.0f);
    const juce::Point<float> power { float (panel.getWidth()) - 21.0f, 21.0f };
    panel.mouseUp (event (panel, power, power));
    check (p.knob ("eq") < 0.5f, "the power button turns it off");
    pump (p, 60);

    drag (graph.placeOf (3), graph.placeOf (3));
    check (p.knob ("eq") < 0.5f && graph.chosenBand() == 3, "a click only chooses a band");
    drag (graph.placeOf (3), { graph.xOf (1500.0f), graph.yOf (-6.0f) });
    check (p.knob ("eq") > 0.5f && std::abs (p.knob ("eq4Freq") - 1500.0f) < 15.0f && std::abs (p.knob ("eq4Gain") + 6.0f) < 0.1f, "dragging a point moves its band and turns the EQ on: " + juce::String (p.knob ("eq4Freq")) + " Hz, " + juce::String (p.knob ("eq4Gain")) + " dB");
    p.undo();
    check (p.knob ("eq") < 0.5f && std::abs (p.knob ("eq4Freq") - 800.0f) < 1.0f && std::abs (p.knob ("eq4Gain")) < 0.01f, "one undo takes the whole drag back");
    p.redo();
    editor.tick (0.016f);
    const auto here = graph.placeOf (3);
    drag (here, here + juce::Point<float> (0.0f, -40.0f), juce::ModifierKeys::shiftModifier);
    check (std::abs (graph.placeOf (3).y - here.y + 6.0f) < 0.5f, "Shift moves it finely");

    drag (graph.placeOf (0), { graph.xOf (90.0f), graph.yOf (6.0f) });
    check (p.knob ("eq1On") > 0.5f && std::abs (p.knob ("eq1Freq") - 90.0f) < 1.0f && std::abs (p.knob ("eq1Q") - 1.41f) < 0.02f, "a cut turns on when it is dragged, and up is resonance");
    twice (graph.placeOf (0));
    check (p.knob ("eq1On") < 0.5f && p.knob ("eq") > 0.5f, "a double click on a point switches it off");
    twice (graph.placeOf (0));
    check (p.knob ("eq1On") > 0.5f, "and on again");
    const float before = p.knob ("eq5Freq");
    drag (graph.placeOf (4), { graph.xOf (880.0f), float (graph.getHeight()) });
    const auto down = graph.placeOf (4);
    const auto* mute = p.state().getParameter ("eq5Gain");
    const auto brightness = [&graph] (float hz, float decibels)
    {
        const auto picture = graph.createComponentSnapshot (graph.getLocalBounds(), true, 2.0f);
        return picture.getPixelAt (juce::roundToInt (2.0f * graph.xOf (hz)), juce::roundToInt (2.0f * graph.yOf (decibels))).getBrightness();
    };
    const auto curveAt = [&p] (float hz)
    {
        const auto now = ekaterina::eqSettings ([&p] (size_t i) { return p.knob (ekaterina::parameterDescriptions[ekaterina::indexOf (ekaterina::Extra::eq) + i].id); });
        return float (ekaterina::EqCurve (now, p.soundRate()).decibels (double (hz)));
    };
    const bool drawn = brightness (700.0f, curveAt (700.0f)) > 0.5f && brightness (3300.0f, curveAt (3300.0f)) > 0.5f;
    check (drawn, "the curve that is heard is drawn: " + juce::String (curveAt (700.0f)) + " dB, " + juce::String (brightness (700.0f, curveAt (700.0f))));
    check (p.knob ("eq5Gain") <= -30.0f && mute->getCurrentValueAsText() == "Muted" && std::abs (down.y - graph.yOf (-200.0f)) < 0.01f && down.y > graph.yOf (-24.0f) + 20.0f, "a point goes down to the bottom edge, and there it is muted");
    drag (down, { graph.xOf (before), graph.yOf (0.0f) });
    check (std::abs (p.knob ("eq5Gain")) < 0.01f, "and comes back to flat");
    twice ({ graph.xOf (5000.0f), graph.yOf (5.0f) });
    check (std::abs (p.knob ("eq6Freq") - 5000.0f) < 50.0f && std::abs (p.knob ("eq6Gain") - 5.0f) < 0.1f && graph.chosenBand() == 5, "a double click on an empty spot brings the nearest free bell");
    const juce::MouseWheelDetails up { 0.0f, 0.1f, false, false, false };
    graph.mouseWheelMove (event (graph, graph.placeOf (5), graph.placeOf (5)), up);
    check (p.knob ("eq6Q") > 1.01f, "the wheel makes it narrower");
    for (const float hz : { 300.0f, 2000.0f })
        twice ({ graph.xOf (hz), graph.yOf (-9.0f) });
    twice ({ graph.xOf (13000.0f), graph.yOf (12.0f) });
    check (p.notice().contains ("in use"), "with the four bells taken it says so");

    juce::StringArray wrong;
    for (const auto& preset : EqPreset::all())
    {
        for (const auto& [id, value] : preset.knobs)
        {
            auto* parameter = p.state().getParameter (id);
            if (parameter == nullptr || value < parameter->getNormalisableRange().start || value > parameter->getNormalisableRange().end)
                wrong.add (juce::String (preset.name) + " " + id);
        }
        preset.apply (p);
        const auto matches = std::count_if (EqPreset::all().begin(), EqPreset::all().end(), [&p] (const auto& other) { return other.isIn (p); });
        if (! preset.isIn (p) || matches != 1 || p.knob ("eq") < 0.5f)
            wrong.add (preset.name);
        if (preset.mainBand() < 0 || preset.mainBand() > 7)
            wrong.add (juce::String (preset.name) + " band");
    }
    check (EqPreset::all().size() == 7 && wrong.isEmpty(), "every preset sets the whole curve and is told apart " + wrong.joinIntoString (", "));
    pump (p, 60);
    EqPreset::all()[2].apply (p);
    pump (p, 60);
    p.undo();
    check (EqPreset::all().back().isIn (p), "one undo takes a whole preset back");
    EqPreset::flatten (p);
    check (p.knob ("eq") > 0.5f && p.knob ("eq1On") < 0.5f && std::abs (p.knob ("eq4Gain")) < 0.01f, "Flat clears the curve");
}

void testSpectrum()
{
    Scope scope;
    Spectrum spectrum;
    int at = 0;
    const auto feed = [&] (int frames, int skip)
    {
        at += skip;
        bool ghost = false;
        for (int f = 0; f < frames; ++f)
        {
            std::vector<float> x (800);
            for (auto& v : x)
                v = 0.5f * float (std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * double (at++) / 48000.0));
            scope.write (x.data(), x.data(), 800);
            spectrum.follow (scope, 48000.0, 0.0167f);
            for (int c = 0; c < Spectrum::columns; ++c)
                ghost = ghost || (spectrum.at (c) > Spectrum::lowest && std::abs (std::log2 (20.0f * std::pow (1000.0f, float (c) / float (Spectrum::columns - 1)) / 1000.0f)) > 0.5f);
        }
        return ! ghost;
    };
    scope.watch (true);
    const bool first = feed (60, 0);
    int top = 0;
    for (int c = 0; c < Spectrum::columns; ++c)
        top = spectrum.at (c) > spectrum.at (top) ? c : top;
    const float peak = 20.0f * std::pow (1000.0f, float (top) / float (Spectrum::columns - 1));
    check (std::abs (peak - 1000.0f) < 40.0f && spectrum.at (top) > -9.0f && spectrum.at (top) < -5.0f, "a tone is drawn in its place and at its level: " + juce::String (peak) + " Hz, " + juce::String (spectrum.at (top)) + " dB");
    scope.watch (false);
    scope.watch (true);
    check (first && feed (60, 12345), "opening the page again never draws sound that is not there");
}

void testHeatmap()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    Editor editor (p);
    editor.show (Editor::View::eq);
    std::vector<EqGraph*> graphs;
    gather (editor, graphs);
    if (graphs.empty())
    {
        check (false, "the EQ page has its graph");
        return;
    }
    auto& graph = *graphs.front();
    std::vector<float> x (800);
    int at = 0;
    for (int f = 0; f < 60; ++f)
    {
        for (auto& v : x)
            v = 0.5f * float (std::sin (2.0 * juce::MathConstants<double>::pi * 1500.0 * double (at++) / 48000.0));
        p.scope().write (x.data(), x.data(), 800);
        graph.follow (0.0167f);
    }
    const auto light = [&graph] (float hz, float decibels)
    {
        const auto picture = graph.createComponentSnapshot (graph.getLocalBounds(), true, 1.0f);
        return picture.getPixelAt (juce::roundToInt (graph.xOf (hz)), juce::roundToInt (graph.yOf (decibels))).getBrightness();
    };
    check (light (1500.0f, 15.0f) > 0.4f && light (1500.0f, -15.0f) > 0.4f && light (950.0f, 15.0f) < 0.15f, "a tone is one line that glows from top to bottom: " + juce::String (light (1500.0f, 15.0f)) + ", " + juce::String (light (950.0f, 15.0f)));
    check (std::abs (light (1500.0f, -15.0f) - light (1500.0f, 29.0f)) > 0.02f, "the spectrum is drawn over the heatmap: " + juce::String (light (1500.0f, -15.0f)) + ", " + juce::String (light (1500.0f, 29.0f)));
}

void testEqTexts()
{
    Processor p;
    juce::StringArray wrong;
    for (size_t i = 0; i < ekaterina::eqKnobCount; ++i)
    {
        auto& parameter = *p.state().getParameter (ekaterina::parameterDescriptions[ekaterina::indexOf (ekaterina::Extra::eq) + i].id);
        for (float at = 0.0f; at <= 1.0f; at += 0.0625f)
        {
            const auto text = parameter.getText (parameter.convertTo0to1 (parameter.convertFrom0to1 (at)), 64);
            if (const auto back = parameter.getText (parameter.getValueForText (text), 64); back != text)
                wrong.add (parameter.paramID + " " + text + " > " + back);
        }
    }
    const auto typed = [&p] (const char* id, const char* text) { auto& q = *p.state().getParameter (id); return q.convertFrom0to1 (q.getValueForText (text)); };
    check (wrong.isEmpty(), "a value typed in the host is the one it shows " + wrong.joinIntoString (", ").substring (0, 300));
    check (std::abs (typed ("eq3Freq", "2.5k") - 2500.0f) < 1.0f && std::abs (typed ("eq3Freq", "440") - 440.0f) < 0.5f && std::abs (typed ("eq3Gain", "-6") + 6.0f) < 0.01f && typed ("eq3Gain", "muted") <= -30.0f && std::abs (typed ("eq3Q", "8") - 8.0f) < 0.01f, "short ways of writing it work too");
}

void testEqInSongs()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    p.choosePartner ("Ooh Choir");
    pump (p, 1200);
    p.setKnob ("blend", 1.0f);
    const float open = loudness (p, 60, 900, 300);
    for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> { { "eq", 1.0f }, { "eq1On", 1.0f }, { "eq1Freq", 15000.0f }, { "eq1Slope", 3.0f } })
        p.setKnob (id, value);
    pump (p, 100);
    const float cut = loudness (p, 60, 900, 300);
    check (open > 0.0f && cut < 0.02f * open, "the EQ reaches both sounds of a blend: " + juce::String (cut / open, 5));

    juce::MemoryBlock block;
    p.getStateInformation (block);
    Processor again;
    again.prepareToPlay (48000.0, 256);
    waitFor (again, "Soft Piano", 20000);
    restore (again, block);
    pump (again, 300);
    check (again.knob ("eq") > 0.5f && std::abs (again.knob ("eq1Freq") - 15000.0f) < 1.0f && std::abs (again.knob ("eq1Slope") - 3.0f) < 0.01f, "a song keeps its EQ");

    auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), int (block.getSize()));
    auto old = juce::ValueTree::fromXml (*xml);
    for (int i = old.getNumChildren(); --i >= 0;)
        if (old.getChild (i).getProperty ("id").toString().startsWith ("eq"))
            old.removeChild (i, nullptr);
    if (auto text = old.createXml())
        juce::AudioProcessor::copyXmlToBinary (*text, block);
    restore (again, block);
    pump (again, 1500);
    check (again.knob ("eq") < 0.5f && again.knob ("eq1On") < 0.5f && std::abs (again.knob ("eq1Freq") - 30.0f) < 0.1f, "a song from before the EQ opens without it");

    p.choosePartner ({});
    const auto saved = p.saveSound ("Ekaterina test EQ");
    waitFor (p, saved, 20000);
    p.choosePreset ("Soft Piano");
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    const bool cleared = p.knob ("eq") < 0.5f;
    p.choosePreset (saved);
    waitFor (p, saved, 20000);
    pump (p, 200);
    check (cleared && p.knob ("eq") > 0.5f && std::abs (p.knob ("eq1Freq") - 15000.0f) < 1.0f, "a saved sound brings its EQ, and the next one starts without it");
    usersounds::folder().getChildFile (saved + ".json").deleteFile();
}

bool waitForVoice (Processor& p, const juce::String& name, int milliseconds = 15000);

struct Song final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setPpqPosition (beat);
        info.setBpm (120.0);
        info.setIsPlaying (rolling);
        info.setTimeSignature (TimeSignature { beatsInBar, 4 });
        return info;
    }

    double beat = 0.0;
    int beatsInBar = 4;
    bool rolling = true;
};

void testMovesPage()
{
    using ekaterina::MoveKind;
    using ekaterina::MoveLane;
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    Editor editor (p);
    editor.show (Editor::View::moves);
    pump (p, 50);
    std::vector<MoveGraph*> graphs;
    gather (editor, graphs);
    std::vector<MovePanel*> panels;
    gather (editor, panels);
    check (graphs.size() == 2 && panels.size() == 2, "Moves has a lane for each effect");
    if (graphs.size() != 2 || panels.size() != 2)
        return;
    auto& graph = *graphs[0];
    check (p.moveLane (MoveKind::underwater).empty() && p.moveLane (MoveKind::fullReverb).empty(), "the lanes begin empty");
    const auto event = [&graph] (juce::Point<float> at, juce::Point<float> from, int buttons = juce::ModifierKeys::leftButtonModifier, int clicks = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (buttons), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &graph, &graph, now, from, now, clicks, at != from };
    };
    const auto at = [&graph] (double bar) { return juce::Point<float> { graph.xOf (bar), graph.screen().getCentreY() }; };
    const auto drag = [&] (double from, double to)
    {
        graph.mouseDown (event (at (from), at (from)));
        graph.mouseDrag (event (at (0.5 * (from + to)), at (from)));
        graph.mouseDrag (event (at (to), at (from)));
        graph.mouseUp (event (at (to), at (from)));
        pump (p, 60);
        editor.tick (0.016f);
    };
    const auto lane = [&p] { return p.moveLane (MoveKind::underwater); };
    drag (1.5, 1.5);
    check (lane() == MoveLane { { 0, 8, true } }, "a click on an empty bar adds eight bars");
    drag (34.5, 34.5);
    check (lane() == MoveLane { { 0, 8, true }, { 32, 40, true } }, "and another one further on");
    drag (8.0, 12.0);
    check (lane()[0] == ekaterina::MoveSection { 0, 12, true }, "its end is dragged");
    drag (12.0, 50.0);
    check (lane()[0] == ekaterina::MoveSection { 0, 32, true }, "up to where the next one begins");
    p.undo();
    pump (p, 60);
    check (lane()[0] == ekaterina::MoveSection { 0, 12, true }, "one undo takes the whole drag back");
    drag (36.0, 46.0);
    check (lane()[1] == ekaterina::MoveSection { 42, 50, true }, "the middle moves the whole section");
    graph.turn (false);
    pump (p, 60);
    check (! lane()[1].clears && lane()[0].clears, "the menu turns only the chosen section");
    check (p.moveLane (MoveKind::fullReverb).empty(), "each effect has its own bars");

    p.choosePreset ("Ooh Choir");
    waitFor (p, "Ooh Choir", 20000);
    p.setKnob ("underwaterDepth", 0.4f);
    p.choosePreset ("Soft Piano");
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    const auto kept = lane();
    check (kept.size() == 2 && std::abs (p.knob ("underwaterDepth") - 0.4f) < 1.0e-3f, "another sound keeps the moves of the song");

    juce::MemoryBlock block;
    p.getStateInformation (block);
    Processor again;
    again.prepareToPlay (48000.0, 256);
    waitFor (again, "Soft Piano", 20000);
    restore (again, block);
    pump (again, 300);
    check (again.moveLane (MoveKind::underwater) == kept && std::abs (again.knob ("underwaterDepth") - 0.4f) < 1.0e-3f, "a project keeps its moves");
    auto old = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (block.getData(), int (block.getSize())));
    old.removeProperty ("underwaterBars", nullptr);
    old.removeProperty ("fullReverbBars", nullptr);
    for (const auto& d : ekaterina::moveDescriptions)
        old.removeChild (old.getChildWithProperty ("id", d.id), nullptr);
    juce::AudioProcessor::copyXmlToBinary (*old.createXml(), block);
    restore (again, block);
    pump (again, 300);
    check (again.moveLane (MoveKind::underwater).empty() && std::abs (again.knob ("underwaterDepth") - 0.8f) < 1.0e-3f, "a project from before the moves opens without them");
    old.setProperty ("underwaterBars", "5 2 clears,a b c,-9 4 comes,,1 2,900000 4 clears", nullptr);
    juce::AudioProcessor::copyXmlToBinary (*old.createXml(), block);
    restore (again, block);
    pump (again, 100);
    check (again.moveLane (MoveKind::underwater) == MoveLane { { 0, 4, false } }, "damaged bars leave only what makes sense");

    graph.mouseDoubleClick (event (at (44.0), at (44.0), juce::ModifierKeys::leftButtonModifier, 2));
    pump (p, 60);
    check (lane() == MoveLane { { 0, 12, true } }, "a double click removes a section");
    p.undo();
    pump (p, 60);
    check (lane() == kept, "and undo brings it back");
    for (const int clicks : { 1, 2 })
    {
        graph.mouseDown (event (at (57.0), at (57.0), juce::ModifierKeys::leftButtonModifier, clicks));
        graph.mouseUp (event (at (57.0), at (57.0), juce::ModifierKeys::leftButtonModifier, clicks));
    }
    graph.mouseDoubleClick (event (at (57.0), at (57.0), juce::ModifierKeys::leftButtonModifier, 2));
    pump (p, 60);
    check (lane().size() == 3 && lane()[2] == ekaterina::MoveSection { 56, 64, true }, "a double click on an empty bar adds one and keeps it");
    juce::MouseWheelDetails down {};
    down.deltaY = -0.5f;
    graph.mouseWheelMove (event (at (4.0), at (4.0), 0), down);
    check (graph.firstBar() == 16 && graphs[1]->firstBar() == 16, "the wheel shows later bars in both lanes");
    down.isReversed = true;
    graph.mouseWheelMove (event (at (4.0), at (4.0), 0), down);
    check (graph.firstBar() == 32, "and goes the way of every list on the Mac with natural scrolling");
    graph.showFrom (100);
    const auto press = [&] (juce::Point<float> where, int clicks)
    {
        graph.mouseDown (event (where, where, juce::ModifierKeys::leftButtonModifier, clicks));
        graph.mouseUp (event (where, where, juce::ModifierKeys::leftButtonModifier, clicks));
        if (clicks > 1)
            graph.mouseDoubleClick (event (where, where, juce::ModifierKeys::leftButtonModifier, clicks));
        pump (p, 20);
        editor.tick (0.016f);
    };
    press ({ float (graph.getWidth()) - 1.0f, graph.screen().getCentreY() }, 1);
    check (lane().back() == ekaterina::MoveSection { 160, 168, true }, "a click at the edge adds the last bar on the screen");
    for (const int clicks : { 1, 2, 3 })
        press (at (121.5), clicks);
    const auto clicked = lane();
    check (std::count (clicked.begin(), clicked.end(), ekaterina::MoveSection { 120, 128, true }) == 1, "three quick clicks on an empty bar leave one section");
    for (const auto& [section, left] : { std::pair { ekaterina::MoveSection { 100, 104, true }, true }, std::pair { ekaterina::MoveSection { 100, 116, true }, true }, std::pair { ekaterina::MoveSection { 156, 164, false }, false } })
    {
        p.setMoveLane (MoveKind::underwater, { section });
        press ({ left ? 0.0f : float (graph.getWidth()), graph.screen().getCentreY() }, 1);
        check (lane() == MoveLane { section } && graph.chosenSection() == 0, "a click at the edge on a section only chooses it");
    }
    p.setMoveLane (MoveKind::underwater, { { 104, 112, true }, { 112, 120, true } });
    for (const int clicks : { 1, 2 })
        graph.mouseDown (event (at (112.0), at (112.0), juce::ModifierKeys::rightButtonModifier, clicks));
    graph.mouseDoubleClick (event (at (112.0), at (112.0), juce::ModifierKeys::rightButtonModifier, 2));
    check (lane().size() == 1, "a right double click removes one section, never its neighbour");
    p.swapSides();
    p.setMoveLane (MoveKind::underwater, { { 110, 111, true } });
    p.swapSides();
    pump (p, 60);
    check (lane() == MoveLane { { 110, 111, true } }, "comparing A and B keeps the moves of the song");
    drag (110.5, 115.5);
    check (lane() == MoveLane { { 115, 116, true } }, "a section of one bar can be moved by its middle");
    drag (116.0, 118.0);
    check (lane() == MoveLane { { 115, 118, true } }, "and made longer by its end");
    struct Changes final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { count += d.nonParameterStateChanged ? 1 : 0; }
        int count = 0;
    } changes;
    p.getStateInformation (block);
    p.setMoveLane (MoveKind::underwater, {});
    p.addListener (&changes);
    restore (p, block);
    check (changes.count == 0 && lane() == MoveLane { { 115, 118, true } }, "opening a project does not mark it as changed");
    p.removeListener (&changes);
    pump (p, 300);
    graph.showFrom (100000);
    check (graph.firstBar() == ekaterina::lastSongBar - MoveGraph::barsShown, "up to the end of the longest song");
}

void testMovesFollowTheSong()
{
    Processor p;
    Song song;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    p.choosePartner ("Ooh Choir");
    pump (p, 1200);
    p.setKnob ("blend", 0.5f);
    p.setPlayHead (&song);
    p.setMoveLane (ekaterina::MoveKind::underwater, { { 0, 8, true } });
    const auto heard = [&] (double beat)
    {
        song.beat = beat;
        pump (p, 200);
        return loudness (p, 96, 400, 100);
    };
    const float intro = heard (0.0);
    const float later = heard (32.0);
    check (later > 0.0f && intro < 0.1f * later, "both sounds of a blend go under water in the intro and not after it: " + juce::String (intro / later, 4));
    check (std::abs (p.songBar() - 8.0) < 1.0e-6, "the window knows the bar of the song");
    song.beatsInBar = 3;
    pump (p, 50);
    check (std::abs (p.songBar() - 32.0 / 3.0) < 1.0e-6, "and counts the bars of the time signature");
    song.rolling = false;
    pump (p, 50);
    check (p.songBar() < 0.0, "nothing is marked while the song is stopped");

    p.choosePartner ({});
    p.setKnob ("vocalOn", 1.0f);
    p.setKnob ("underwaterDepth", 1.0f);
    check (waitForVoice (p, Processor::defaultVoice), "a voice is ready to sing alone");
    pump (p, 1500);
    const auto sungAfterStopping = [&]
    {
        song.beat = 0.0;
        song.rolling = true;
        loudness (p, 84, 60, 20);
        song.rolling = false;
        return loudness (p, 84, 60, 20);
    };
    const float under = sungAfterStopping();
    p.setMoveLane (ekaterina::MoveKind::underwater, {});
    pump (p, 1500);
    const float plain = sungAfterStopping();
    check (plain > 0.0f && under > 0.8f * plain, "with Samples alone a key also sounds as it is once the song stops: " + juce::String (under / plain, 3));
    p.setPlayHead (nullptr);
}

void testKnobSaysWhatMovesIt()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    Editor editor (p);
    auto* air = firstKnob (editor, "Air");
    check (air != nullptr, "the Air knob is on the Play page");
    if (air == nullptr)
        return;
    const auto target = size_t (6);
    const auto picture = [air] { return air->createComponentSnapshot (air->getLocalBounds(), true, 1.0f); };
    const auto differs = [] (const juce::Image& a, const juce::Image& b)
    {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                    return true;
        return false;
    };
    check (p.movedBy (target) == "Wheel", "Air starts with the wheel on it and says so");
    p.clearRoutes (target);
    air->followModulation();
    const auto plain = picture();
    const auto drop = [air] (ekaterina::Source source) { air->itemDropped ({ int (source), nullptr, {} }); };
    drop (ekaterina::Source::macro1);
    check (p.movedBy (target) == "Macro 1" && p.notice().contains ("Macro 1 now moves Air"), "a dropped source is named and explained: " + p.notice());
    const auto one = picture();
    drop (ekaterina::Source::macro2);
    drop (ekaterina::Source::macro2);
    const auto two = picture();
    check (p.movedBy (target) == "Macro 2 +1" && differs (plain, one) && differs (one, two), "each new source changes what the knob says, and a repeated one adds nothing");
    air->toggleSource (ekaterina::Source::macro1);
    check (p.movedBy (target) == "Macro 2" && p.routeFor (target, ekaterina::Source::macro1) == 0, "the menu takes off one source and leaves the other");
    air->toggleSource (ekaterina::Source::macro3);
    check (p.movedBy (target) == "Macro 3 +1", "the menu connects a source, and the newest is named even in an earlier slot");
    p.clearRoutes (target);
    air->followModulation();
    check (p.movedBy (target).isEmpty() && ! differs (plain, picture()), "a knob with nothing moving it looks as before");
    air->itemDragEnter ({ int (ekaterina::Source::lfo1), nullptr, {} });
    const auto offeredFirst = picture();
    air->itemDragEnter ({ int (ekaterina::Source::macro4), nullptr, {} });
    check (differs (offeredFirst, picture()), "the knob under a dragged source names it");
    air->itemDragExit ({ 0, nullptr, {} });

    drop (ekaterina::Source::macro1);
    p.setKnob ("mod2Amount", 0.0f);
    check (p.movedBy (target).isEmpty(), "a source with no amount is not named");
    p.setKnob ("mod2Amount", 0.3f);
    p.setKnob ("mod6Target", float (target));
    p.setKnob ("mod6Amount", 0.3f);
    p.setKnob ("mod6Source", float (int (ekaterina::Source::macro1)));
    check (p.movedBy (target) == "Macro 1", "a source connected twice counts once");
    bool safe = true;
    for (int i = int (ekaterina::Source::count); i <= 31; ++i)
    {
        p.setKnob ("mod6Source", float (i));
        safe = safe && p.movedBy (target) == "Macro 1";
    }
    check (safe, "a source number that does not exist is never named");
    for (const auto view : { Editor::View::play, Editor::View::sound, Editor::View::motion, Editor::View::effects, Editor::View::eq, Editor::View::samples })
    {
        editor.show (view);
        drop (ekaterina::Source::macro1);
        editor.tick (0.016f);
        check (editor.shownMessage().contains ("now moves Air"), "the message is on the open page");
    }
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
    const float together = loudness (p, 60, 900, 300);
    p.setKnob ("blend", 0.0f);
    loudness (p, 60);
    const float quiet = loudness (p, 60, 900, 300);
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
    for (const int place : { 1, 13, int (ekaterina::authorSpaces.size()) })
    {
        const auto& made = ekaterina::authorSpaces[size_t (place - 1)];
        p.choosePlace (place);
        pump (p, 700);
        const double wet = tail();
        p.setKnob ("spacePlace", 0.0f);
        p.setKnob ("spaceType", 0.0f);
        pump (p, 500);
        const double cloud = tail();
        p.choosePlace (place);
        pump (p, 700);
        check (std::abs (wet - cloud) > 0.03 * cloud, juce::String (made.name) + " is not the reverb of the engine: " + juce::String (wet, 3) + " against " + juce::String (cloud, 3));
        check (wet > 1.05 * dry && p.state().getParameter ("spacePlace")->getCurrentValueAsText() == made.name && std::abs (p.knob ("spaceLength") - made.seconds) < 0.06f,
               juce::String ("the place ") + made.name + " rings with its own length: " + juce::String (wet, 3) + " against " + juce::String (dry, 3));
    }
    {
        juce::MemoryBlock song;
        p.getStateInformation (song);
        Processor reopened;
        reopened.prepareToPlay (48000.0, 256);
        reopened.setStateInformation (song.getData(), int (song.getSize()));
        pump (reopened, 700);
        check (juce::roundToInt (reopened.knob ("spacePlace")) == int (ekaterina::authorSpaces.size()), "a song keeps its place");
    }
    p.setKnob ("spaceType", float (Processor::mineSpace - 1));
    p.choosePlace (0);
    pump (p, 500);
    check (p.knob ("spacePlace") == 0.0f && juce::roundToInt (p.knob ("spaceType")) == Processor::mineSpace - 1, "leaving a place returns to the type that was chosen");
    p.choosePlace (3);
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
    check (p.knob ("spacePlace") == 0.0f, "a dropped recording takes over from a place");
    check (tail() > 1.5 * dry + 1.0e-3, "the recorded space rings");
    usersounds::spacesFolder().getChildFile (p.spaceName() + ".wav").deleteFile();
    clap.deleteFile();
}

/** Studio quality doubles the engine's rate: a place keeps its level there, and the first types the one finished songs have. */
void testPlacesKeepTheirLevelAtEveryRate()
{
    const auto folder = ekaterina::installedDataFolder().getChildFile ("Samples").getChildFile ("spaces");
    const auto level = [&folder] (int type, int place, double rate)
    {
        const auto kernel = ekaterina::loadSpace (folder.getChildFile (ekaterina::shippedSpaceFile (type, place)), rate, 0.0, place > 0);
        if (kernel == nullptr)
            return std::nan ("");
        const int count = int (rate);
        std::vector<float> left (static_cast<size_t> (count));
        for (int i = 0; i < count; ++i)
            for (int k = 0; k < 40; ++k)
                left[size_t (i)] += float (0.02 * std::sin (juce::MathConstants<double>::twoPi * (230.0 + 61.0 * k) * i / rate + 1.7 * k * k));
        const auto dry = left;
        auto right = left;
        ekaterina::Convolver convolver;
        convolver.allocate();
        for (int at = 0; at + 256 <= count; at += 256)
            convolver.process (left.data() + at, right.data() + at, 256, *kernel, 1.0f);
        double sum = 0.0;
        for (int i = count / 2; i < count - 256; ++i)
            sum += std::pow (double (left[size_t (i)]) - dry[size_t (i)], 2.0) + std::pow (double (right[size_t (i)]) - dry[size_t (i)], 2.0);
        return 10.0 * std::log10 (sum / rate + 1.0e-20);
    };
    int found = 0;
    for (int place = 1; place <= int (ekaterina::authorSpaces.size()); ++place)
        found += ekaterina::loadSpace (folder.getChildFile (ekaterina::shippedSpaceFile (0, place)), 48000.0, 0.0, true) != nullptr ? 1 : 0;
    check (found == int (ekaterina::authorSpaces.size()), "every place of the menu has its recording: " + juce::String (found));
    const auto tail = [&folder] (double rate, double from)
    {
        const auto kernel = ekaterina::loadSpace (folder.getChildFile (ekaterina::shippedSpaceFile (0, 24)), rate, 0.0, true);
        ekaterina::Convolver convolver;
        convolver.allocate();
        std::vector<float> left (static_cast<size_t> ((from + 0.4) * rate) / 256 * 256, 0.0f);
        left[0] = 1.0f;
        auto right = left;
        for (size_t at = 0; at + 256 <= left.size(); at += 256)
            convolver.process (left.data() + at, right.data() + at, 256, *kernel, 1.0f);
        double sum = 0.0;
        for (size_t i = size_t (from * rate); i < left.size(); ++i)
            sum += double (left[i]) * left[i];
        return 10.0 * std::log10 (sum + 1.0e-20);
    };
    const double late = tail (96000.0, 7.2) - tail (48000.0, 7.2) + 3.0;
    check (std::abs (late) < 1.5, "the longest place rings to its end at twice the rate: " + juce::String (late, 2) + " dB");
    check (tail (192000.0, 5.9) < tail (192000.0, 4.6) - 12.0, "at four times the rate the longest place fades before its end");
    const double place = level (0, 1, 96000.0) - level (0, 1, 48000.0);
    const double type = level (2, 0, 96000.0) - level (2, 0, 48000.0);
    check (std::abs (place) < 0.4, "a place is as loud at twice the rate: " + juce::String (place, 2) + " dB");
    check (std::abs (type - 3.0) < 0.4, "Room keeps the level finished songs have: " + juce::String (type, 2) + " dB");
}

void testStudioQuality()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Warm Pad");
    waitFor (p, "Warm Pad", 20000);
    pump (p, 200);
    check (p.quality() == Processor::Quality::studioAlways && p.getLatencySamples() == ekaterina::Decimator::latency, "studio quality is on from the start");
    p.setQuality (Processor::Quality::normal);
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
    p.setQuality (Processor::Quality::normal);
    juce::MemoryBlock block;
    p.getStateInformation (block);
    Processor fresh;
    fresh.prepareToPlay (48000.0, 256);
    waitFor (fresh, Processor::defaultPreset, 20000);
    pump (fresh, 200);
    restore (fresh, block);
    waitFor (fresh, "Glass Pad", 20000);
    pump (fresh, 200);
    check (fresh.getLatencySamples() == 0 && fresh.quality() == Processor::Quality::normal, "a project restored while running keeps the quality it was saved with");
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

/** The notes of "Layout Piano", the layout FL Studio opens with. */
void testComputerLayout (Processor& p, Keyboard& keys)
{
    const std::vector<std::pair<juce::String, std::vector<int>>> rows {
        { "zxcvbnm,./", { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64 } },
        { "sdghjl;", { 49, 51, 54, 56, 58, 61, 63 } },
        { "qwertyuiop[]", { 60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77, 79 } },
        { "2356790=", { 61, 63, 66, 68, 70, 73, 75, 78 } },
        { "afk'148-", { -1, -1, -1, -1, -1, -1, -1, -1 } },
    };
    const auto hold = [&keys] (const juce::String& down)
    {
        keys.followComputerKeys ([&down] (const juce::KeyPress& k)
        {
            for (const auto c : down)
                if (k == juce::KeyPress (int (c)))
                    return true;
            return false;
        });
    };
    const auto sounding = [&p]
    {
        std::vector<int> notes;
        for (int note = 0; note < 128; ++note)
            if (p.keyboard().isNoteOn (1, note))
                notes.push_back (note);
        return notes;
    };
    juce::String wrong;
    for (const auto& [row, notes] : rows)
        for (int i = 0; i < row.length(); ++i)
        {
            const auto key = row.substring (i, i + 1);
            hold (key);
            const std::vector<int> expected = notes[size_t (i)] < 0 ? std::vector<int> {} : std::vector<int> { notes[size_t (i)] };
            if (sounding() != expected || ! keys.keyPressed (juce::KeyPress (int (row[i]))))
                wrong << key;
            hold ("");
            if (! sounding().empty())
                wrong << key;
        }
    check (wrong.isEmpty(), "every computer key plays the note FL Studio gives it" + (wrong.isEmpty() ? juce::String() : ", except " + wrong));
    hold ("z");
    keys.keyStateChanged (false);
    check (sounding().empty(), "the piano follows the real keys: with none down, nothing stays on");
    hold ("zcb");
    check (sounding() == std::vector<int> { 48, 52, 55 }, "a chord sounds whole");
    hold (",q");
    check (sounding() == std::vector<int> { 60 }, "two keys with the same note play it once");
    hold ("q");
    check (sounding() == std::vector<int> { 60 }, "and it lasts until the second one is let go");
    keys.focusLost (juce::Component::focusChangedDirectly);
    check (sounding().empty(), "leaving the window lets every key go");
    check (! keys.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)), "shortcuts are not notes");
}

/** The app's window: the editor beside a button and a text box that also want the keyboard. */
void testComputerKeysComeBack (juce::Component& editor, Keyboard& keys)
{
    juce::Component window;
    juce::TextButton options { "Options" };
    juce::TextEditor box;
    window.setSize (editor.getWidth(), editor.getHeight() + 60);
    window.addAndMakeVisible (editor);
    window.addAndMakeVisible (options);
    window.addAndMakeVisible (box);
    options.setBounds (0, editor.getHeight(), 80, 30);
    box.setBounds (90, editor.getHeight(), 80, 30);
    window.setTopLeftPosition (-20000, -20000);
    window.addToDesktop (0);
    window.setVisible (true);
    window.grabKeyboardFocus();
    keys.takeComputerKeys();
    check (keys.hasKeyboardFocus (false), "the piano has the computer keys as soon as the window opens");
    box.grabKeyboardFocus();
    keys.takeComputerKeys();
    check (box.hasKeyboardFocus (false), "a text box keeps them while somebody types");
    box.giveAwayKeyboardFocus();
    keys.takeComputerKeys();
    check (keys.hasKeyboardFocus (false), "and the piano has them back afterwards");
    options.grabKeyboardFocus();
    const bool taken = options.hasKeyboardFocus (false);
    keys.takeComputerKeys();
    check (taken && keys.hasKeyboardFocus (false), "a button that was clicked does not keep them");
    window.removeFromDesktop();
    window.removeChildComponent (&editor);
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
    check (! keyboards.front()->keyPressed (juce::KeyPress ('z')), "inside a host the piano leaves the computer keys alone");
    keyboards.front()->playFromComputerKeys();
    check (resting() == keyboards.front(), "in the standalone app the computer keys go to the piano");
    testComputerLayout (p, *keyboards.front());
    testComputerKeysComeBack (*editor, *keyboards.front());
}

bool waitForVoice (Processor& p, const juce::String& name, int milliseconds)
{
    const auto end = juce::Time::getMillisecondCounter() + juce::uint32 (milliseconds);
    while (juce::Time::getMillisecondCounter() < end)
    {
        pump (p, 30);
        if (const auto kit = p.voiceKit(); kit != nullptr && juce::String (kit->name) == name)
            return true;
    }
    return false;
}

juce::File writeAcapella (const juce::String& name, bool silent = false)
{
    const double rate = 44100.0;
    juce::AudioBuffer<float> audio (2, int (3.0 * rate));
    audio.clear();
    double phase = 0.0;
    for (int i = 0; i < audio.getNumSamples() && ! silent; ++i)
    {
        const double t = i / rate;
        if (std::fmod (t, 1.0) > 0.75)
            continue;
        phase += 220.0 * std::exp2 (4.0 * std::floor (t) / 12.0) / rate;
        double x = 0.0;
        for (int h = 1; h <= 12; ++h)
            x += std::sin (2.0 * M_PI * h * phase) / h;
        const double edge = std::min (1.0, std::min (std::fmod (t, 1.0), 0.75 - std::fmod (t, 1.0)) * 100.0);
        audio.setSample (0, i, float (0.2 * edge * x));
        audio.setSample (1, i, float (0.2 * edge * x));
    }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name + ".wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    return file;
}

void testSamplesModes()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    check (p.voiceKit() == nullptr && p.samplesMode() == 0, "no voice is loaded until somebody uses the Samples page");
    check (p.voiceList().size() >= 14, "the shipped voices are listed: " + juce::String (int (p.voiceList().size())));
    const float piano = loudness (p, 60);
    p.chooseVoice ("Ruby");
    check (waitForVoice (p, "Ruby") && p.samplesMode() == 1, "choosing a voice loads it and the keys play it");
    p.setKnob ("space", 0.0f);
    pump (p, 300);
    const float voice = loudness (p, 69);
    p.setKnob ("vocalLevel", -24.0f);
    pump (p, 300);
    const float low = loudness (p, 69);
    check (voice > 1.0e-3f && low < 0.12f * voice, "with Samples alone the sound stays quiet");
    p.setKnob ("vocalOn", 2.0f);
    pump (p, 100);
    check (loudness (p, 60) > 0.3f * piano, "with Both the sound plays again");
    p.setKnob ("vocalLevel", 0.0f);
    p.setKnob ("vocalOn", 1.0f);
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, 69, uint8_t (100)), 0);
    p.processBlock (buffer, on);
    p.setKnob ("vocalOn", 0.0f);
    p.outputPeak();
    pump (p, 100);
    const float held = p.outputPeak();
    pump (p, 2500);
    p.outputPeak();
    pump (p, 100);
    check (held > 1.0e-3f && p.outputPeak() < 0.02f * held, "changing what the keys play lets held notes go");
    p.setKnob ("vocalOn", 1.0f);
    p.stepPreset (1);
    check (p.samplesMode() == 0, "stepping to another sound plays that sound");

    juce::AudioBuffer<float> large (2, 8192);
    p.setKnob ("vocalOn", 1.0f);
    juce::MidiBuffer late;
    late.addEvent (juce::MidiMessage::noteOn (1, 69, uint8_t (100)), 6000);
    p.processBlock (large, late);
    check (large.getMagnitude (0, 5900) < 0.05f && large.getMagnitude (6000, 2192) > 0.01f, "a block larger than announced keeps the timing of its notes");
    p.setQuality (Processor::Quality::studioAlways);
    pump (p, 200);
    check (loudness (p, 69) > 1.0e-3f, "the voice plays in studio quality");
}

double heardPitch (Processor& p, int note)
{
    juce::AudioBuffer<float> all (2, 24000);
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, note, uint8_t (100)), 0);
    for (int at = 0; at < all.getNumSamples(); at += 240)
    {
        juce::AudioBuffer<float> part (all.getArrayOfWritePointers(), 2, at, 240);
        p.processBlock (part, on);
        on.clear();
    }
    int best = 0;
    double top = -1.0;
    const float* x = all.getReadPointer (0);
    for (int lag = 60; lag < 400; ++lag)
    {
        double cross = 0.0;
        double a = 1.0e-12;
        double b = 1.0e-12;
        for (int i = 9000; i < 18000; ++i)
        {
            cross += double (x[i]) * double (x[i + lag]);
            a += double (x[i]) * double (x[i]);
            b += double (x[i + lag]) * double (x[i + lag]);
        }
        if (const double score = cross / std::sqrt (a * b); score > top + 0.02)
        {
            top = score;
            best = lag;
        }
    }
    juce::MidiBuffer off;
    off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    juce::AudioBuffer<float> rest (2, 256);
    p.processBlock (rest, off);
    pump (p, 100);
    return 48000.0 / best;
}

void testSamplesDetails()
{
    Processor p;
    p.prepareToPlay (48000.0, 4096);
    waitFor (p, "Soft Piano", 20000);
    p.importVoice (writeAcapella ("Ekaterina Broken", true).getSiblingFile ("Ekaterina nothing.wav"));
    pump (p, 500);
    check (p.samplesMode() == 0 && p.notice().isNotEmpty(), "a refused file leaves the sound playing: " + p.notice());

    p.chooseVoice ("Ivory");
    waitForVoice (p, "Ivory");
    p.setKnob ("space", 0.0f);
    p.setKnob ("echo", 0.0f);
    p.setKnob ("vocalRelease", 0.05f);
    pump (p, 200);
    juce::AudioBuffer<float> block (2, 4096);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 72, uint8_t (100)), 0);
    for (int i = 0; i < 5; ++i)
    {
        p.processBlock (block, midi);
        midi.clear();
    }
    const float held = block.getMagnitude (0, 4096);
    midi.addEvent (juce::MidiMessage::noteOff (1, 72), 0);
    p.processBlock (block, midi);
    check (held > 1.0e-3f && block.getMagnitude (0, 600) > 0.4f * held && block.getMagnitude (3600, 400) < 0.05f * held, "a voice that ends inside a large block fades instead of stopping dead");

    const double centre = heardPitch (p, 72);
    p.sendBend (1.0f);
    pump (p, 30);
    p.setKnob ("vocalOn", 0.0f);
    pump (p, 60);
    p.sendBend (0.0f);
    pump (p, 60);
    p.setKnob ("vocalOn", 1.0f);
    pump (p, 60);
    const double again = heardPitch (p, 72);
    check (std::abs (1200.0 * std::log2 (again / centre)) < 15.0, "the wheel moved while Samples is off still counts: " + juce::String (centre, 1) + " and " + juce::String (again, 1) + " Hz");
}

void testClosingWhileListening()
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Ekaterina Long Voice.wav");
    file.deleteFile();
    {
        juce::AudioBuffer<float> audio (1, 192000 * 10);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, 0.4f * float (std::sin (2.0 * M_PI * 220.0 * i / 192000.0)));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (192000.0).withNumChannels (1).withBitsPerSample (16));
        for (int i = 0; i < 20; ++i)
            writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
    for (const int moment : { 300, 1500, 3000 })
    {
        auto p = std::make_unique<Processor>();
        p->prepareToPlay (48000.0, 256);
        waitFor (*p, "Soft Piano", 20000);
        p->importVoice (file);
        pump (*p, moment);
        const auto began = juce::Time::getMillisecondCounterHiRes();
        p.reset();
        const double took = juce::Time::getMillisecondCounterHiRes() - began;
        const auto left = usersounds::voicesFolder().getChildFile ("Ekaterina Long Voice");
        check (took < 1500.0 && (! left.exists() || left.getChildFile ("map.json").existsAsFile()), "closing " + juce::String (moment) + " ms into a long recording is prompt and leaves nothing half saved, " + juce::String (took, 0) + " ms");
        left.deleteRecursively();
    }
    file.deleteFile();
}

void testSamplesInProjects()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    p.chooseVoice ("Sable");
    waitForVoice (p, "Sable");
    pump (p, 100);
    p.setKnob ("vocalFormant", 3.0f);
    p.setKnob ("vocalMode", 2.0f);
    p.setKnob ("vocalSeed", 321.0f);
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    Processor q;
    q.prepareToPlay (48000.0, 256);
    restore (q, saved);
    check (waitForVoice (q, "Sable") && std::abs (q.knob ("vocalFormant") - 3.0f) < 1.0e-3f && q.knob ("vocalMode") > 1.5f && std::abs (q.knob ("vocalSeed") - 321.0f) < 0.5f, "a project brings back its voice and its chop");

    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), int (saved.getSize()));
    auto tree = juce::ValueTree::fromXml (*xml);
    for (const auto& d : ekaterina::vocalDescriptions)
        tree.removeChild (tree.getChildWithProperty ("id", d.id), nullptr);
    tree.removeProperty ("voice", nullptr);
    tree.setProperty ("schema", 4, nullptr);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), old);
    restore (q, old);
    pump (q, 300);
    bool initial = true;
    for (const auto& d : ekaterina::vocalDescriptions)
        initial = initial && std::abs (q.knob (d.id) - d.initial) < 1.0e-3f;
    check (initial && q.voiceName() == Processor::defaultVoice, "a project from before the Samples page opens with it off");

    p.chooseVoice ("Coral");
    waitForVoice (p, "Coral");
    pump (p, 100);
    p.undo();
    check (waitForVoice (p, "Sable"), "undo brings the previous voice back");
    p.redo();
    check (waitForVoice (p, "Coral"), "redo returns to the newer voice");
}

void testOwnVoice()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    p.importVoice (writeAcapella ("Ekaterina Silent", true));
    pump (p, 600);
    check (p.notice().contains ("silent") && p.voiceName() == Processor::defaultVoice, "a silent recording is refused with its reason: " + p.notice());
    p.importVoice (writeAcapella ("Ekaterina Test Voice"));
    const bool arrived = waitForVoice (p, "Ekaterina Test Voice");
    const auto kit = p.voiceKit();
    check (arrived && kit != nullptr && kit->slices.size() == 3, "a dropped acapella becomes a voice cut by note: " + juce::String (kit != nullptr ? int (kit->slices.size()) : -1) + " cuts, " + p.notice());
    if (! arrived)
        return;
    check (std::abs (kit->slices[0].root - 57.0f) < 0.1f && std::abs (kit->slices[2].root - 65.0f) < 0.1f, "its notes are read right");
    const auto listed = [&p] { return std::any_of (p.voiceList().begin(), p.voiceList().end(), [] (const auto& v) { return v.name == "Ekaterina Test Voice" && v.kind == "Mine"; }); };
    pump (p, 200);
    check (listed(), "it is listed under Mine");
    p.cutVoice ("Ekaterina Test Voice", true);
    pump (p, 800);
    check (p.voiceIsCutByPhrase ("Ekaterina Test Voice") && p.voiceKit() != nullptr && p.voiceKit() != kit, "it can be cut by phrase");
    check (! p.deleteVoice ("Ruby"), "a shipped voice cannot be deleted");
    check (p.deleteVoice ("Ekaterina Test Voice") && ! listed() && p.voiceName() == Processor::defaultVoice, "a voice of mine can be deleted");
}

void testBounce()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    juce::String error;
    check (p.bounceChop (error) == juce::File() && error.isNotEmpty(), "without a voice there is nothing to drag: " + error);
    p.chooseVoice ("Ruby");
    waitForVoice (p, "Ruby");
    p.setKnob ("vocalMode", 2.0f);
    for (const bool wide : { false, true })
    {
        p.setQuality (wide ? Processor::Quality::studioAlways : Processor::Quality::normal);
        pump (p, 200);
        const auto began = juce::Time::getMillisecondCounterHiRes();
        const auto file = p.bounceChop (error);
        const double took = juce::Time::getMillisecondCounterHiRes() - began;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        const int wanted = int (std::lround (8.0 * 60.0 / p.tempo() * 48000.0));
        const bool right = reader != nullptr && reader->lengthInSamples == wanted && reader->sampleRate == 48000.0 && reader->numChannels == 2;
        check (right, juce::String (wide ? "in studio quality " : "") + "the chop is saved as exactly two bars, in " + juce::String (took, 0) + " ms");
        if (right)
        {
            juce::AudioBuffer<float> audio (2, wanted);
            reader->read (&audio, 0, wanted, 0, true, true);
            const float seam = std::abs (audio.getSample (0, 0) - audio.getSample (0, wanted - 1));
            check (audio.getMagnitude (0, wanted) > 0.02f && audio.getMagnitude (0, wanted) < 0.95f && seam < 0.05f, "it sounds, does not clip and loops, seam " + juce::String (seam, 4));
        }
        reader.reset();
        file.deleteFile();
    }
}

void testSpokenPage()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    juce::String spoken;
    for (const auto& v : p.voiceList())
        if (v.isSpoken() && spoken.isEmpty())
            spoken = v.name;
    check (spoken.isNotEmpty() && p.voiceList().front().isSpoken(), "the spoken phrases open the list");
    p.setKnob ("vocalMode", 2.0f);
    p.setKnob ("vocalWhole", 0.0f);
    p.chooseVoice (spoken);
    check (waitForVoice (p, spoken) && p.voiceKit()->spoken && p.knob ("vocalMode") > 0.5f && p.knob ("vocalMode") < 1.5f && p.knob ("vocalWhole") > 0.5f, "choosing speech puts one whole phrase on every key");
    p.setKnob ("vocalMode", 0.0f);
    p.chooseVoice (spoken);
    check (p.knob ("vocalMode") < 0.5f, "going from one speaker to another keeps the way it is played");
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    editor.show (Editor::View::samples);
    editor.tick (0.016f);
    std::vector<WavePanel*> waves;
    collect (editor, waves);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto at = juce::Point<float> (60.0f, 80.0f);
    waves.front()->mouseDown ({ source, at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, waves.front(), waves.front(), juce::Time(), at, juce::Time(), 1, false });
    pump (p, 60);
    check (p.slicePlaying() == 0, "clicking a phrase plays it");
    p.setKnob ("echo", 0.0f);
    p.setKnob ("space", 0.0f);
    juce::String error;
    const auto& slice = p.voiceKit()->slices[1];
    const double seconds = double (slice.end - slice.start) / p.voiceKit()->rate;
    const auto file = p.bouncePhrase (1, error);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    const double lasts = reader != nullptr ? double (reader->lengthInSamples) / reader->sampleRate : 0.0;
    check (reader != nullptr && lasts > seconds - 0.05 && lasts < seconds + 3.0, "a phrase dragged to the song is whole: " + juce::String (seconds, 2) + " s in a file of " + juce::String (lasts, 2) + " s, " + file.getFileName());
    reader.reset();
    file.deleteFile();
    p.setKnob ("space", 0.5f);
    p.setKnob ("spaceType", 0.0f);
    p.setKnob ("spaceLength", 14.0f);
    const auto far = p.bouncePhrase (1, error);
    reader.reset (formats.createReaderFor (far));
    const double rings = reader != nullptr ? double (reader->lengthInSamples) / reader->sampleRate : 0.0;
    double ending = 0.0;
    if (reader != nullptr)
    {
        juce::AudioBuffer<float> whole (2, int (reader->lengthInSamples));
        reader->read (&whole, 0, whole.getNumSamples(), 0, true, true);
        const int fade = int (0.05 * reader->sampleRate);
        const float last = whole.getMagnitude (whole.getNumSamples() - 6 * fade, 5 * fade);
        ending = juce::Decibels::gainToDecibels (last / whole.getMagnitude (0, whole.getNumSamples()), -200.0f);
    }
    check (rings > seconds + 5.0 && rings < seconds + 30.0 && ending < -60.0, "a phrase in a long reverb is dragged with its whole tail: " + juce::String (rings, 2) + " s, down to " + juce::String (ending, 1) + " dB");
    reader.reset();
    far.deleteFile();
    p.chooseVoice ("Ruby");
    check (p.knob ("vocalMode") > 1.5f && p.knob ("vocalWhole") < 0.5f, "leaving speech plays a singer as before");
    check (p.bouncePhrase (999, error) == juce::File() && error.isNotEmpty(), "a phrase that is not there gives no file");
    const auto asBefore = [] (const Processor& q) { return q.knob ("vocalMode") > 1.5f && q.knob ("vocalWhole") < 0.5f; };
    p.chooseVoice (spoken);
    juce::MemoryBlock song;
    p.getStateInformation (song);
    Processor reopened;
    reopened.prepareToPlay (48000.0, 256);
    reopened.setStateInformation (song.getData(), int (song.getSize()));
    reopened.openVoices();
    check (! asBefore (reopened), "a song saved with speech opens with it");
    reopened.chooseVoice ("Ruby");
    check (asBefore (reopened), "leaving speech in a song opened again plays a singer as before");
    const auto openedWith = [&] (const juce::String& voice)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (song.getData(), int (song.getSize()));
        xml->setAttribute ("voice", voice);
        juce::MemoryBlock changed;
        juce::AudioProcessor::copyXmlToBinary (*xml, changed);
        auto q = std::make_unique<Processor>();
        q->prepareToPlay (48000.0, 256);
        q->setStateInformation (changed.getData(), int (changed.getSize()));
        q->openVoices();
        return q;
    };
    const auto absent = openedWith ("A Speaker From Another Mac");
    absent->chooseVoice (spoken);
    absent->chooseVoice ("Ruby");
    check (asBefore (*absent), "a song whose speaker is not installed still plays a singer as before");
    const auto stale = openedWith ("Ruby");
    stale->setKnob ("vocalMode", 0.0f);
    stale->setKnob ("vocalWhole", 1.0f);
    stale->chooseVoice ("Ivory");
    check (stale->knob ("vocalMode") < 0.5f && stale->knob ("vocalWhole") > 0.5f, "going from singer to singer keeps the way it is played, whatever an older version left in the song");
    Processor steps;
    steps.prepareToPlay (48000.0, 256);
    steps.openVoices();
    steps.chooseVoice ("Ruby");
    steps.setKnob ("vocalMode", 2.0f);
    steps.setKnob ("vocalWhole", 0.0f);
    pump (steps, 20);
    steps.chooseVoice (spoken);
    pump (steps, 20);
    steps.chooseVoice ("Ruby");
    pump (steps, 20);
    steps.undo();
    check (steps.voiceName() == spoken && ! asBefore (steps), "undo returns to speech");
    steps.chooseVoice ("Ivory");
    check (asBefore (steps), "leaving speech after an undo plays a singer as before");
    steps.chooseVoice (spoken);
    const auto own = writeAcapella ("Own take after speech");
    steps.importVoice (own);
    const auto limit = juce::Time::getMillisecondCounter() + 20000;
    while (steps.voiceName() == spoken && juce::Time::getMillisecondCounter() < limit)
        pump (steps, 5);
    pump (steps, 20);
    check (steps.voiceName() != spoken && asBefore (steps), "an own recording dropped over speech is played as a singer");
    if (steps.voiceName() != spoken)
        steps.deleteVoice (steps.voiceName());
    own.deleteFile();
}

void testSamplesPage()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    editor.show (Editor::View::samples);
    check (waitForVoice (p, Processor::defaultVoice) && p.samplesMode() == 0, "opening the page loads the voice and changes nothing of the sound");
    std::vector<WavePanel*> waves;
    collect (editor, waves);
    editor.tick (0.016f);
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto at = juce::Point<float> (60.0f, 120.0f);
    waves.front()->mouseDown ({ source, at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, waves.front(), waves.front(), juce::Time(), at, juce::Time(), 1, false });
    pump (p, 60);
    check (p.samplesMode() == 1 && p.slicePlaying() == 0, "clicking a cut plays it and turns Samples on");
    for (const float mode : { 0.0f, 1.0f, 2.0f })
    {
        p.setKnob ("vocalMode", mode);
        editor.tick (0.016f);
        check (editor.createComponentSnapshot (editor.getLocalBounds()).isValid(), "the page draws in " + p.state().getParameter ("vocalMode")->getCurrentValueAsText());
    }
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> from, int clicks = 1, int keys = 0)
{
    return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | keys), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, juce::Time(), from, juce::Time(), clicks, at != from };
}

void drag (juce::Component& c, juce::Point<float> from, juce::Point<float> to, int keys = 0)
{
    c.mouseDown (mouse (c, from, from, 1, keys));
    for (int i = 1; i <= 20; ++i)
        c.mouseDrag (mouse (c, from + (to - from) * (float (i) / 20.0f), from, 1, keys));
    c.mouseUp (mouse (c, to, from, 1, keys));
}

void testDrawingAnLfo()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    editor.show (Editor::View::motion);
    std::vector<WaveGraph*> graphs;
    std::vector<LfoPanel*> panels;
    collect (editor, graphs);
    collect (editor, panels);
    auto& graph = *graphs.front();
    const auto place = [&graph] (float x, float y) { return juce::Point<float> (graph.xOf (x), graph.yOf (y)); };
    check (p.wave (0).isEmpty(), "a fresh LFO has no drawing");
    graph.mouseDown (mouse (graph, place (0.25f, 1.0f), place (0.25f, 1.0f)));
    graph.mouseUp (mouse (graph, place (0.25f, 1.0f), place (0.25f, 1.0f)));
    pump (p, 60);
    check (p.wave (0).isEmpty() && ! p.canUndo(), "a click without moving draws nothing");
    drag (graph, place (0.0f, 0.0f), place (0.2f, 0.0f));
    graph.mouseDown (mouse (graph, place (0.25f, 1.0f), place (0.25f, 1.0f)));
    graph.mouseDrag (mouse (graph, place (0.4f, 0.3f), place (0.25f, 1.0f)));
    check (! p.wave (0).isEmpty(), "a drag draws while it moves");
    graph.mouseDrag (mouse (graph, place (0.25f, 1.0f), place (0.25f, 1.0f)));
    graph.mouseDrag (mouse (graph, place (0.25f, 1.0f).translated (0.0f, -3.0f), place (0.25f, 1.0f)));
    graph.mouseUp (mouse (graph, place (0.25f, 1.0f), place (0.25f, 1.0f)));
    pump (p, 60);
    check (p.wave (0).isEmpty() && ! p.canUndo(), "a drag that ends where it began leaves the plain shape");
    drag (graph, place (0.25f, 1.0f), place (0.12f, -0.52f));
    pump (p, 60);
    const auto drawn = p.wave (0);
    check (drawn.points.size() == 5 && std::abs (drawn.points[1].x - 0.125f) < 1.0e-4f && std::abs (drawn.points[1].y + 0.5f) < 1.0e-4f, "a dragged point lands on the nearest lines of the grid");
    drag (graph, place (0.75f, -1.0f), place (0.7f, -0.6f), juce::ModifierKeys::shiftModifier);
    check (std::abs (p.wave (0).points[3].x - 0.7f) < 0.003f, "with Shift it lands anywhere");
    pump (p, 60);
    graph.mouseDoubleClick (mouse (graph, place (0.9f, 0.8f), place (0.9f, 0.8f), 2));
    pump (p, 60);
    check (p.wave (0).points.size() == 6 && p.wave (0).isValid(), "a double click adds a point");
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    const auto whole = p.wave (0);
    graph.mouseDoubleClick (mouse (graph, place (0.9f, 0.8f), place (0.9f, 0.8f), 2));
    pump (p, 60);
    check (p.wave (0).points.size() == 5, "another double click removes it");
    graph.mouseDoubleClick (mouse (graph, place (0.9f, 0.8f), place (0.9f, 0.8f), 3));
    check (p.wave (0).points.size() == 5, "a third quick click does nothing");
    graph.mouseDoubleClick (mouse (graph, place (0.0f, 0.0f), place (0.0f, 0.0f), 2));
    check (p.wave (0).points.size() == 5, "the ends stay");
    p.undo();
    check (p.wave (0) == whole, "undo brings the point back");
    p.undo();
    p.undo();
    check (p.wave (0) == drawn, "and then the drawing before it");
    p.undo();
    check (p.wave (0).isEmpty(), "and at last the plain shape");
    p.redo();
    check (p.wave (0) == drawn, "redo draws it again");
    p.swapSides();
    p.setWave (0, {});
    p.swapSides();
    check (p.wave (0) == drawn, "each side of A / B keeps its own drawing");
    {
        Processor other;
        other.prepareToPlay (48000.0, 256);
        restore (other, saved);
        waitFor (other, "Soft Piano", 20000);
        pump (other, 200);
        check (other.wave (0) == whole && other.wave (1).isEmpty(), "a project brings its drawings back");
        restore (other, stateWith ("Soft Piano", "1.0"));
        pump (other, 200);
        check (other.wave (0).isEmpty(), "a project without drawings clears them");
    }
    graph.mouseDown (mouse (graph, place (0.5f, 0.0f), place (0.5f, 0.0f)));
    graph.mouseDrag (mouse (graph, place (0.5f, 0.3f), place (0.5f, 0.0f)));
    p.setWave (0, whole);
    graph.mouseDrag (mouse (graph, place (0.5f, 0.6f), place (0.5f, 0.0f)));
    graph.mouseUp (mouse (graph, place (0.5f, 0.6f), place (0.5f, 0.0f)));
    check (p.wave (0) == whole, "a drawing that arrives during a drag is not overwritten");
    p.setWave (0, drawn);
    editor.tick (0.016f);
    int refused = 0;
    const juce::StringArray damaged { "{}", "[]", "{\"base\":0,\"points\":[]}", "{\"base\":0,\"points\":[[0,0,0]]}", "{\"base\":9,\"points\":[[0,0,0],[1,0,0]]}", "{\"base\":0,\"points\":[[0,0],[1,0]]}",
                                      "{\"base\":0,\"points\":[[0,0,0],[0.8,0,0],[0.2,0,0],[1,0,0]]}", "{\"base\":0,\"points\":[[0,7,0],[1,0,0]]}" };
    for (const auto& text : damaged)
    {
        ekaterina::Drawing read = drawn;
        refused += ! ekaterina::drawingFromVar (juce::JSON::parse (text), read) && read.isEmpty() ? 1 : 0;
    }
    check (refused == damaged.size(), "damaged drawings are refused (" + juce::String (refused) + " of " + juce::String (damaged.size()) + ")");
    const auto name = p.saveSound ("Drawn test");
    waitFor (p, name, 20000);
    p.choosePreset ("Warm Pad");
    waitFor (p, "Warm Pad", 20000);
    pump (p, 200);
    check (p.wave (0).isEmpty(), "another sound comes without the drawing");
    p.choosePreset (name);
    waitFor (p, name, 20000);
    pump (p, 200);
    check (p.wave (0) == drawn, "a saved sound keeps its drawing");
    const auto file = usersounds::folder().getChildFile (name + ".json");
    const auto load = [&file] { return ekaterina::loadPreset (file, usersounds::folder(), ekaterina::SampleFormat::int16, [] { return false; }, ekaterina::installedDataFolder().getChildFile ("Samples")); };
    const bool savedWell = load().waves[0] == drawn;
    auto json = juce::JSON::parse (file.loadFileAsString());
    json.getDynamicObject()->setProperty ("lfo1Wave", "scribble");
    file.replaceWithText (juce::JSON::toString (json));
    const auto broken = load();
    check (savedWell && broken.program == nullptr && broken.error.contains ("lfo1Wave"), "a saved sound with a damaged drawing says so: " + broken.error);
    file.deleteFile();
    panels.front()->show (1);
    editor.tick (0.016f);
    drag (graph, place (0.5f, 0.0f), place (0.5f, 0.5f));
    check (p.wave (1).isEmpty(), "a random shape cannot be drawn");
    p.setKnob ("lfo2Shape", 1.0f);
    editor.tick (0.016f);
    drag (graph, place (0.25f, 1.0f), place (0.25f, 0.25f));
    check (p.wave (1).base == 1 && std::abs (p.wave (1).points[1].y - 0.25f) < 1.0e-4f && p.wave (0) == drawn, "each LFO keeps its own drawing");
}

ekaterina::Drawing flat (float height) { return { 0, { { 0.0f, height, 0.0f }, { 1.0f, height, 0.0f } } }; }

void testDrawingsInBlendAndChop()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    p.choosePreset ("Warm Pad");
    waitFor (p, "Warm Pad", 20000);
    pump (p, 200);
    p.addRoute (ekaterina::Source::lfo1, ekaterina::targetLevel);
    p.setKnob ("mod" + juce::String (p.routeFor (ekaterina::targetLevel, ekaterina::Source::lfo1)) + "Amount", 0.8f);
    std::array<juce::String, 2> names;
    for (int i = 0; i < 2; ++i)
    {
        p.setWave (0, flat (i == 0 ? 1.0f : -1.0f));
        names[size_t (i)] = p.saveSound (i == 0 ? "Drawn high" : "Drawn low");
        waitFor (p, names[size_t (i)], 20000);
        pump (p, 100);
    }
    std::array<float, 2> level {};
    {
        Processor main;
        main.prepareToPlay (48000.0, 256);
        waitFor (main, "Soft Piano", 20000);
        main.setKnob ("blend", 1.0f);
        for (int i = 0; i < 2; ++i)
        {
            main.choosePartner (names[size_t (i)]);
            pump (main, 1000);
            level[size_t (i)] = loudness (main, 60, 900, 300);
        }
    }
    for (const auto& name : names)
        usersounds::folder().getChildFile (name + ".json").deleteFile();
    check (level[0] > 1.3f * level[1], "a blended sound plays its own drawing: " + juce::String (level[0], 4) + " against " + juce::String (level[1], 4));

    Processor singer;
    singer.prepareToPlay (48000.0, 256);
    waitFor (singer, "Soft Piano", 20000);
    singer.chooseVoice ("Ruby");
    waitForVoice (singer, "Ruby");
    singer.setKnob ("vocalMode", 2.0f);
    singer.addRoute (ekaterina::Source::lfo1, 5);
    singer.setKnob ("mod" + juce::String (singer.routeFor (5, ekaterina::Source::lfo1)) + "Amount", 0.8f);
    singer.setKnob ("tone", 1000.0f);
    std::array<float, 2> bounced {};
    for (int i = 0; i < 2; ++i)
    {
        singer.setWave (0, flat (i == 0 ? 1.0f : -1.0f));
        juce::String error;
        const auto file = singer.bounceChop (error);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        if (const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file)); reader != nullptr)
        {
            juce::AudioBuffer<float> audio (2, int (reader->lengthInSamples));
            reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
            bounced[size_t (i)] = audio.getRMSLevel (0, 0, audio.getNumSamples());
        }
        file.deleteFile();
    }
    check (bounced[1] > 0.0f && bounced[0] > 1.2f * bounced[1], "the exported chop follows the drawing: " + juce::String (bounced[0], 4) + " against " + juce::String (bounced[1], 4));
}

struct Gestures final : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { outside += open == 1 ? 0 : 1; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { wrong += open++ == 0 ? 0 : 1; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { wrong += --open == 0 ? 0 : 1; }
    int open = 0;
    int outside = 0;
    int wrong = 0;
};

void testKnobSteps()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    pump (p, 200);
    juce::StringArray wrong;
    for (auto* raw : p.getParameters())
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (raw);
        if (parameter == nullptr || parameter->paramID.startsWith ("mod") || parameter->paramID == "vocalSeed" || parameter->paramID == "vocalSlice" || parameter->paramID == "spacePlace")
            continue;
        const auto& range = parameter->getNormalisableRange();
        const auto steps = Steps::of (*parameter);
        bool good = steps.values.size() >= 2 && steps.values.size() < 40 && steps.marks.size() >= 2 && juce::exactlyEqual (steps.values.front(), range.start) && juce::exactlyEqual (steps.values.back(), range.end);
        for (size_t i = 1; i < steps.values.size(); ++i)
            good = good && steps.values[i] > steps.values[i - 1] && std::abs (Steps::placeOf (steps, *parameter, steps.values[i]) - double (i)) < 1.0e-3;
        for (const float m : steps.marks)
            good = good && std::any_of (steps.values.begin(), steps.values.end(), [m, &range] (float v) { return std::abs (v - m) < 1.0e-3f * (range.end - range.start); });
        if (! good)
            wrong.add (parameter->paramID);
    }
    check (wrong.isEmpty(), "every knob stops at steps from end to end and every tick is one of them " + wrong.joinIntoString (", "));

    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    editor.show (Editor::View::play);
    auto& dial = *firstKnob (editor, "Echo")->getChildComponent (0);
    p.setKnob ("echo", 0.337f);
    const juce::Point<float> from (40.0f, 40.0f);
    dial.mouseDown (mouse (dial, from, from));
    dial.mouseUp (mouse (dial, from, from));
    check (std::abs (p.knob ("echo") - 0.337f) < 1.0e-5f, "touching a knob leaves a value between steps alone");
    drag (dial, from, from.translated (0.0f, -40.0f));
    const float stepped = p.knob ("echo");
    check (stepped > 0.4f && std::abs (20.0f * stepped - std::round (20.0f * stepped)) < 1.0e-3f, "turning it stops every 5 % (" + juce::String (stepped, 4) + ")");
    drag (dial, from, from.translated (0.0f, 7.0f), juce::ModifierKeys::shiftModifier);
    check (std::abs (p.knob ("echo") - (stepped - 7.0f / 900.0f)) < 1.0e-3f, "with Shift it moves freely");
    drag (dial, from, from.translated (0.0f, 2000.0f));
    check (p.knob ("echo") < 1.0e-6f, "it reaches the bottom");
    drag (dial, from, from.translated (0.0f, -2000.0f));
    check (std::abs (p.knob ("echo") - 1.0f) < 1.0e-6f, "and the top");
    p.setKnob ("echo", 0.337f);
    drag (dial, from, from.translated (0.0f, 2.0f));
    check (std::abs (p.knob ("echo") - 0.337f) < 1.0e-5f, "a tremble of the hand leaves it alone");
    Gestures gestures;
    p.addListener (&gestures);
    const auto wheel = [&] (float amount, int buttons)
    {
        const juce::MouseEvent at (juce::Desktop::getInstance().getMainMouseSource(), from, juce::ModifierKeys (buttons), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &dial, &dial, juce::Time(), from, juce::Time(), 1, false);
        dial.mouseWheelMove (at, { 0.0f, amount, false, false, false });
    };
    wheel (0.1f, 0);
    check (std::abs (p.knob ("echo") - 0.35f) < 1.0e-4f, "the wheel goes to the next step");
    wheel (-0.1f, 0);
    check (std::abs (p.knob ("echo") - 0.3f) < 1.0e-4f, "and back to the one before");
    dial.mouseDown (mouse (dial, from, from));
    dial.mouseDrag (mouse (dial, from.translated (0.0f, -30.0f), from));
    wheel (0.1f, juce::ModifierKeys::leftButtonModifier);
    dial.mouseDrag (mouse (dial, from.translated (0.0f, -60.0f), from));
    dial.mouseUp (mouse (dial, from, from));
    drag (dial, from, from.translated (0.0f, -40.0f), juce::ModifierKeys::altModifier);
    auto* echo = p.state().getParameter ("echo");
    check (std::abs (echo->getValue() - echo->getDefaultValue()) < 1.0e-5f, "Alt and click returns to the default and stays there");
    p.removeListener (&gestures);
    check (gestures.wrong == 0 && gestures.open == 0 && gestures.outside == 0, "every turn begins and ends once for the host, with nothing outside");
    editor.show (Editor::View::motion);
    {
        std::vector<Knob*> shownKnobs;
        collect (editor, shownKnobs);
        juce::StringArray names;
        for (auto* knob : shownKnobs)
            if (knob->isShowing() || knob->getParentComponent()->isVisible())
                names.add (knob->getChildComponent (0)->getTitle());
        bool whole = true;
        for (const auto* name : { "Attack", "Decay", "Sustain", "Release" })
            whole = whole && names.contains (name);
        for (const auto& name : names)
            whole = whole && name.length() > 1;
        check (whole, "every knob says its whole name: " + names.joinIntoString (", "));
    }
    p.setKnob ("lfo1Sync", 1.0f);
    auto* beats = [&]() -> juce::Component*
    {
        std::vector<Knob*> knobs;
        collect (editor, knobs);
        for (auto* knob : knobs)
        {
            const float before = p.knob ("lfo1Beats");
            auto& d = *knob->getChildComponent (0);
            if (d.getTitle() != "Rate")
                continue;
            drag (d, from, from.translated (0.0f, -40.0f));
            if (p.knob ("lfo1Beats") < before)
                return &d;
        }
        return nullptr;
    }();
    check (beats != nullptr, "in Sync, turning Rate to the right goes to shorter notes");
}

void testInstantAttackIsDrawn()
{
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    editor.show (Editor::View::motion);
    p.setKnob ("env1Sustain", 1.0f);
    const auto topOfEdge = [&]
    {
        editor.tick (0.016f);
        const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
        const int row = 58 + 574 - 106 - 12 - 118 + 48;
        for (int x = 320; x < 440; ++x)
            if (image.getPixelAt (x, row).getBrightness() > 0.5f)
                return x;
        return -1;
    };
    p.setKnob ("env1Attack", 0.001f);
    const auto* knob = p.state().getParameter ("env1Attack");
    const int instant = topOfEdge();
    check (knob->getCurrentValueAsText() == "0 ms" && std::abs (instant - 328) <= 1, "an attack of 0 ms is a vertical line (" + juce::String (instant) + ")");
    p.setKnob ("env1Attack", 1.0f);
    const int slow = topOfEdge();
    check (knob->getCurrentValueAsText() == "1.00 s" && slow > instant + 9, "a slow attack leans (" + juce::String (slow) + ")");
}

void settle (Editor& editor)
{
    for (int i = 0; i < 14; ++i)
    {
        juce::Thread::sleep (45);
        editor.tick (0.016f);
    }
}

double difference (const juce::Image& a, const juce::Image& b)
{
    double sum = 0.0;
    for (int y = 0; y < a.getHeight(); y += 3)
        for (int x = 0; x < a.getWidth(); x += 3)
        {
            const auto p = a.getPixelAt (x, y);
            const auto q = b.getPixelAt (x, y);
            sum += std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
        }
    return 9.0 * sum / double (a.getWidth() * a.getHeight());
}

void testThemes()
{
    const auto file = theme::file();
    file.deleteFile();
    theme::load();
    check (theme::chosen() == theme::Name::original && theme::isPlain() && ! theme::isMoving() && juce::approximatelyEqual (theme::brightness(), 0.8f) && juce::approximatelyEqual (theme::speed(), 0.18f),
           "without a saved choice the window keeps its original colours, brightness 80 % and speed 18 %");
    file.replaceWithText ("{\"theme\": \"Neon\", \"brightness\": 9, \"speed\": \"fast\"}");
    theme::load();
    check (theme::chosen() == theme::Name::neon && theme::brightness() <= 1.0f && juce::approximatelyEqual (theme::speed(), 0.18f), "settings out of range are brought back inside");
    file.replaceWithText ("not json");
    theme::load();
    check (theme::chosen() == theme::Name::original, "a damaged settings file opens the original look");
    file.deleteFile();
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        waitFor (p, "Soft Piano", 20000);
        std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
        auto& editor = dynamic_cast<Editor&> (*made);
        editor.show (Editor::View::sound);
        const auto before = editor.createComponentSnapshot (editor.getLocalBounds());
        editor.showSettings (true);
        std::vector<SettingsPanel*> panels;
        std::vector<Browser*> browsers;
        collect (editor, panels);
        collect (editor, browsers);
        check (editor.settingsShown() && ! browsers.front()->isVisible() && editor.createKeyboardFocusTraverser()->getDefaultComponent (&editor) == nullptr, "the settings take the place of the sound list and leave the keyboard to the host");
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        for (int i = 1; i < theme::count; ++i)
        {
            const auto at = juce::Point<float> (60.0f, 100.0f + 48.0f * float (i));
            panels.front()->mouseDown ({ source, at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, panels.front(), panels.front(), juce::Time(), at, juce::Time(), 1, false });
            check (theme::chosen() == theme::Name (i) && juce::JSON::parse (file.loadFileAsString())["theme"].toString() == theme::names[size_t (i)], "a click chooses and keeps " + juce::String (theme::names[size_t (i)]));
            editor.showSettings (false);
            settle (editor);
            const double changed = difference (before, editor.createComponentSnapshot (editor.getLocalBounds()));
            check (changed > 1.0, "it changes the window (" + juce::String (changed, 2) + ")");
            editor.show (Editor::View::play);
            theme::setBrightness (1.0f);
            editor.tick (0.016f);
            const auto play = editor.createComponentSnapshot (editor.getLocalBounds());
            int seam = 0;
            for (int y = 60; y < 480; y += 20)
                for (const int x : { 310, 1158 })
                {
                    const auto in = play.getPixelAt (x == 310 ? x + 2 : x - 3, y);
                    const auto out = play.getPixelAt (x == 310 ? x - 3 : x + 2, y);
                    seam = std::max ({ seam, std::abs (in.getRed() - out.getRed()), std::abs (in.getGreen() - out.getGreen()), std::abs (in.getBlue() - out.getBlue()) });
                }
            check (seam <= 2, "the eclipse meets the background without an edge (" + juce::String (seam) + ")");
            theme::setBrightness (theme::usualBrightness);
            editor.show (Editor::View::sound);
            editor.showSettings (true);
        }
        theme::setSpeed (0.0f);
        settle (editor);
        const auto still = theme::shade (theme::Name::holo, { 300.0f, 300.0f }, juce::Colours::white);
        settle (editor);
        check (! theme::isMoving() && theme::shade (theme::Name::holo, { 300.0f, 300.0f }, juce::Colours::white) == still, "at speed 0 the colours stand still");
        theme::load();
        check (theme::chosen() == theme::Name::holo && juce::approximatelyEqual (theme::speed(), 0.18f), "the next window opens with the kept theme");
        panels.front()->choose (theme::Name::original);
        editor.showSettings (false);
        settle (editor);
        const double left = difference (before, editor.createComponentSnapshot (editor.getLocalBounds()));
        check (theme::isPlain() && left < 0.05, "Default brings back the original window (" + juce::String (left, 4) + ")");
    }
    file.deleteFile();
    theme::load();
}

struct RepaintCount final : juce::CachedComponentImage
{
    explicit RepaintCount (int& n) : whole (n) {}
    void paint (juce::Graphics&) override {}
    bool invalidateAll() override { ++whole; return true; }
    bool invalidate (const juce::Rectangle<int>&) override { return true; }
    void releaseResources() override {}
    int& whole;
};

void testColoursMove()
{
    const auto file = theme::file();
    file.replaceWithText ("{\"theme\": \"Holo\", \"brightness\": 0.4, \"speed\": 0.5}");
    theme::load();
    theme::choose (theme::Name::neon);
    theme::setSpeed (0.9f);
    file.replaceWithText ("{\"theme\": \"Holo\", \"brightness\": 0.3, \"speed\": 0.5}");
    theme::save (theme::Setting::theme);
    const auto json = juce::JSON::parse (file.loadFileAsString());
    check (json["theme"].toString() == "Neon" && std::abs (double (json["brightness"]) - 0.3) < 1.0e-6 && std::abs (double (json["speed"]) - 0.5) < 1.0e-6, "keeping one setting leaves what another program wrote in the others");
    file.deleteFile();
    theme::load();
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    auto* canvas = editor.findChildWithID (theme::canvasId);
    int whole = 0;
    canvas->setCachedComponentImage (new RepaintCount (whole));
    const auto repaints = [&]
    {
        whole = 0;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        while (juce::Time::getMillisecondCounterHiRes() - start < 1000.0)
        {
            juce::Thread::sleep (12);
            editor.tick (0.012f);
        }
        return whole;
    };
    check (repaints() == 0, "Default never repaints the whole window");
    theme::choose (theme::Name::holo);
    settle (editor);
    const auto place = juce::Point<float> (300.0f, 300.0f);
    const auto before = theme::shade (theme::Name::holo, place, juce::Colours::white);
    const int moving = repaints();
    check (moving >= 8 && moving <= 21 && theme::shade (theme::Name::holo, place, juce::Colours::white) != before, "moving colours repaint the window at most 20 times a second (" + juce::String (moving) + ")");
    theme::setSpeed (0.0f);
    settle (editor);
    check (repaints() == 0, "at speed 0 the window rests");
    theme::setBrightness (0.2f);
    check (repaints() == 1, "a new brightness repaints it once");
    theme::choose (theme::Name::original);
    settle (editor);
    check (theme::isPlain() && repaints() == 0, "back in Default it rests again");
    canvas->setCachedComponentImage (nullptr);
    theme::load();
}

juce::ValueTree projectOf (Processor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    return juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (block.getData(), int (block.getSize())));
}

juce::MemoryBlock packed (const juce::ValueTree& project)
{
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*project.createXml(), block);
    return block;
}

void testProjectsCarryTheirSound()
{
    const auto file = usersounds::folder().getChildFile ("Recipe test.json");
    const auto write = [&file] (float gain)
    {
        auto json = juce::JSON::parse (ekaterina::installedDataFolder().getChildFile ("Presets/Violet Analog.json").loadFileAsString());
        json.getDynamicObject()->setProperty ("name", "Recipe test");
        json.getDynamicObject()->setProperty ("category", "Mine");
        json["patch"]["master"].getDynamicObject()->setProperty ("gainDb", gain);
        usersounds::folder().createDirectory();
        file.replaceWithText (juce::JSON::toString (json));
    };
    const auto level = [] (const juce::MemoryBlock& project)
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        restore (p, project);
        waitFor (p, "Recipe test", 20000);
        pump (p, 200);
        return juce::Decibels::gainToDecibels (loudness (p, 60, 400, 250));
    };
    write (0.0f);
    juce::ValueTree project;
    juce::ValueTree blended;
    float before = 0.0f;
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        waitFor (p, "Soft Piano", 20000);
        p.choosePreset ("Recipe test");
        waitFor (p, "Recipe test", 20000);
        pump (p, 200);
        before = juce::Decibels::gainToDecibels (loudness (p, 60, 400, 250));
        project = projectOf (p);
        p.choosePreset ("Soft Piano");
        waitFor (p, "Soft Piano", 20000);
        p.choosePartner ("Recipe test");
        p.setKnob ("blend", 1.0f);
        pump (p, 1500);
        blended = projectOf (p);
    }
    auto old = project.createCopy();
    old.removeProperty ("recipe", nullptr);
    auto damaged = project.createCopy();
    damaged.setProperty ("recipe", "{\"patch\": 3}", nullptr);
    auto outside = project.createCopy();
    auto far = juce::JSON::parse (project["recipe"].toString());
    far.getDynamicObject()->setProperty ("samples", "../../../elsewhere/map.json");
    outside.setProperty ("recipe", juce::JSON::toString (far), nullptr);

    write (-18.0f);
    check (std::abs (level (packed (project)) - before) < 1.5f, "a song keeps its sound after the preset changes");
    check (level (packed (old)) < before - 12.0f, "a song from before recipes opens with the installed preset");
    check (level (packed (damaged)) < before - 12.0f && level (packed (outside)) < before - 12.0f, "a damaged recipe or one that points outside falls back to the installed preset");
    check (blended["blendRecipe"].toString() == project["recipe"].toString(), "the blended sound travels too");
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        restore (p, packed (blended));
        waitFor (p, "Soft Piano", 20000);
        pump (p, 1500);
        check (projectOf (p)["blendRecipe"].toString() == project["recipe"].toString(), "opening and saving a song leaves the blended sound as it was");
    }
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        restore (p, packed (project));
        waitFor (p, "Recipe test", 20000);
        p.setKnob ("studioSource", 1.0f);
        p.setKnob ("studio", 0.5f);
        pump (p, 1200);
        check (projectOf (p)["recipe"].toString() == project["recipe"].toString(), "loading a studio instrument keeps the song's sound");
        p.setKnob ("studio", 0.0f);
        const auto saved = p.saveSound ("Recipe copy");
        waitFor (p, saved, 20000);
        pump (p, 200);
        check (std::abs (juce::Decibels::gainToDecibels (loudness (p, 60, 400, 250)) - before) < 1.5f, "saving from that song saves what is heard");
        usersounds::folder().getChildFile (saved + ".json").deleteFile();
        p.choosePreset ("Soft Piano");
        waitFor (p, "Soft Piano", 20000);
        p.choosePreset ("Recipe test");
        waitFor (p, "Recipe test", 20000);
        pump (p, 200);
        check (juce::Decibels::gainToDecibels (loudness (p, 60, 400, 250)) < before - 12.0f, "choosing the preset again brings its current version");
    }
    file.deleteFile();
    check (std::abs (level (packed (project)) - before) < 1.5f, "a song still plays a sound that was deleted");
}

void testLfoOpensCalm()
{
    Processor p;
    const auto shownName = [&p] (const char* id) { auto* parameter = p.state().getParameter (id); return parameter != nullptr ? parameter->getName (64) : juce::String(); };
    check (shownName ("space") == "Reverb" && shownName ("spaceLength") == "Reverb Length" && shownName ("spaceType") == "Reverb Type", "the host sees Reverb under the same IDs");
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    const auto wheelSource = [&p] { return juce::roundToInt (p.knob ("mod1Source")); };
    check (std::abs (p.knob ("lfo1Rate") - 1.0f) < 0.01f && wheelSource() == int (ekaterina::Source::vibratoByWheel), "LFO 1 opens at one turn a second");
    p.setKnob ("lfo1Rate", 5.0f);
    p.setKnob ("mod1Source", float (int (ekaterina::Source::lfo1ByWheel)));
    pump (p, 100);
    const auto song = projectOf (p);
    Processor again;
    again.prepareToPlay (48000.0, 256);
    restore (again, packed (song));
    waitFor (again, "Soft Piano", 20000);
    pump (again, 200);
    check (std::abs (again.knob ("lfo1Rate") - 5.0f) < 0.01f && juce::roundToInt (again.knob ("mod1Source")) == int (ekaterina::Source::lfo1ByWheel), "a song saved before keeps its speed and its wheel");
    again.choosePreset ("Warm Pad");
    waitFor (again, "Warm Pad", 20000);
    pump (again, 200);
    check (std::abs (again.knob ("lfo1Rate") - 1.0f) < 0.01f, "choosing a preset brings the calm speed");
}

void testRecipesAtTheEdges()
{
    const auto fileOf = [] (const juce::String& name) { return usersounds::folder().getChildFile (name + ".json"); };
    const auto write = [&fileOf] (const juce::String& name, float gain, const juce::String& blend)
    {
        auto json = juce::JSON::parse (ekaterina::installedDataFolder().getChildFile ("Presets/Violet Analog.json").loadFileAsString());
        json.getDynamicObject()->setProperty ("name", name);
        json.getDynamicObject()->setProperty ("category", "Mine");
        json.getDynamicObject()->setProperty ("blend", blend);
        json["patch"]["master"].getDynamicObject()->setProperty ("gainDb", gain);
        usersounds::folder().createDirectory();
        fileOf (name).replaceWithText (juce::JSON::toString (json));
    };
    const auto gainOf = [] (const juce::String& recipe) { return recipe.isEmpty() ? -99.0f : float (juce::JSON::parse (recipe)["patch"]["master"]["gainDb"]); };
    write ("Edge A", 0.0f, {});
    write ("Edge B", 0.0f, {});
    write ("Edge Duo", 0.0f, "Edge B");
    juce::ValueTree song;
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        waitFor (p, "Soft Piano", 20000);
        p.choosePreset ("Edge A");
        waitFor (p, "Edge A", 20000);
        p.choosePartner ("Edge B");
        pump (p, 600);
        p.setKnob ("studioSource", 3.0f);
        p.setKnob ("studio", 0.5f);
        pump (p, 130);
        p.choosePartner ("Warm Pad");
        p.choosePartner ("Edge B");
        pump (p, 1500);
        song = projectOf (p);
        check (std::abs (gainOf (song["blendRecipe"].toString())) < 0.1f, "leaving a blend and coming back while something loads keeps its recipe");
    }
    write ("Edge A", -18.0f, {});
    write ("Edge B", -18.0f, {});
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        restore (p, packed (song));
        waitFor (p, "Edge A", 20000);
        pump (p, 600);
        check (std::abs (gainOf (projectOf (p)["blendRecipe"].toString())) < 0.1f, "the song opens with its own blend");
        const auto saved = p.saveSound ("Edge A");
        waitFor (p, saved, 20000);
        check (saved != "Edge A" && gainOf (fileOf ("Edge A").loadFileAsString()) < -17.0f && std::abs (gainOf (fileOf (saved).loadFileAsString())) < 0.1f, "saving from an old song keeps the newer sound and writes beside it: " + saved);
        fileOf (saved).deleteFile();
        p.choosePreset ("Edge Duo");
        waitFor (p, "Edge Duo", 20000);
        pump (p, 600);
        check (gainOf (projectOf (p)["blendRecipe"].toString()) < -17.0f, "a preset chosen now brings the installed version of its blend");
    }
    fileOf ("Edge A").deleteFile();
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        restore (p, packed (song));
        waitFor (p, "Edge A", 20000);
        pump (p, 300);
        auto* volume = p.state().getParameter ("volume");
        const float before = p.knob ("volume");
        volume->beginChangeGesture();
        volume->setValueNotifyingHost (volume->convertTo0to1 (-20.0f));
        volume->endChangeGesture();
        pump (p, 100);
        p.undo();
        pump (p, 300);
        check (std::abs (p.knob ("volume") - before) < 0.05f && p.presetName() == "Edge A", "undo works in a song whose sound was deleted");
    }
    for (const auto* name : { "Edge B", "Edge Duo" })
        fileOf (name).deleteFile();
}

void testExportWaitsForTheSound()
{
    juce::ValueTree project;
    {
        Processor p;
        p.prepareToPlay (48000.0, 256);
        waitFor (p, "Soft Piano", 20000);
        p.choosePreset ("Warm Pad");
        waitFor (p, "Warm Pad", 20000);
        p.choosePartner ("Ooh Choir");
        p.setKnob ("blend", 1.0f);
        pump (p, 1500);
        project = projectOf (p);
    }
    Processor p;
    p.setNonRealtime (true);
    p.prepareToPlay (48000.0, 256);
    restore (p, packed (project));
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, uint8_t (100)), 0);
    float heard = 0.0f;
    for (int i = 0; i < 188; ++i)
    {
        p.processBlock (buffer, midi);
        midi.clear();
        heard = std::max (heard, buffer.getMagnitude (0, 256));
    }
    check (heard > 0.01f && p.presetName() == "Warm Pad", "an export that starts right after opening the song has its first note (" + juce::String (heard, 4) + ")");
    p.setKnob ("studioSource", 3.0f);
    p.setKnob ("studio", 1.0f);
    p.processBlock (buffer, midi);
    check (p.loadStatus().startsWith ("Ready"), "a studio instrument that comes in during the export is loaded before going on");
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 400; ++i)
        p.processBlock (buffer, midi);
    const double each = (juce::Time::getMillisecondCounterHiRes() - start) / 400.0;
    check (each < 1.0, "once loaded the export does not wait again (" + juce::String (each, 3) + " ms per block)");
}

void testEclipseIsSharpOnEveryScreen()
{
    Eclipse eclipse;
    eclipse.setSize (848, 470);
    eclipse.strike (60, 1.0f);
    eclipse.advance (0.1f, 0.5f, 1.0f, juce::Colour (0xffe3a869));
    const auto once = eclipse.createComponentSnapshot (eclipse.getLocalBounds(), true, 1.0f);
    for (const float pixels : { 1.25f, 2.0f, 3.0f })
    {
        const auto shown = eclipse.createComponentSnapshot (eclipse.getLocalBounds(), true, pixels);
        double sum = 0.0;
        int worst = 0;
        int count = 0;
        for (int y = 2; y < 468; y += 5)
            for (int x = 2; x < 846; x += 5)
            {
                const auto a = once.getPixelAt (x, y);
                const auto b = shown.getPixelAt (int ((float (x) + 0.5f) * pixels), int ((float (y) + 0.5f) * pixels));
                const float away = std::abs (std::hypot (float (x) - 423.5f, float (y) - 234.5f) - Eclipse::discRadius);
                const int off = std::max ({ std::abs (a.getRed() - b.getRed()), std::abs (a.getGreen() - b.getGreen()), std::abs (a.getBlue() - b.getBlue()) });
                sum += off;
                ++count;
                worst = std::max (worst, away > 4.0f ? off : 0);
            }
        check (sum / count < 1.5 && worst < 24 && shown.getPixelAt (3, 3).getAlpha() == 255, "the eclipse is the same picture at " + juce::String (pixels, 2) + "x (" + juce::String (sum / count, 2) + ", worst " + juce::String (worst) + ")");
    }
    eclipse.setSize (424, 235);
    check (eclipse.createComponentSnapshot (eclipse.getLocalBounds(), true, 2.0f).getWidth() == 848, "it follows a new size");
}

void testHiddenEclipseRests()
{
    theme::load();
    Processor p;
    p.prepareToPlay (48000.0, 256);
    waitFor (p, "Soft Piano", 20000);
    std::unique_ptr<juce::AudioProcessorEditor> made (p.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    std::vector<Eclipse*> eclipses;
    collect (editor, eclipses);
    int drawn = 0;
    eclipses.front()->setCachedComponentImage (new RepaintCount (drawn));
    const auto pictures = [&] (Editor::View view, bool playing)
    {
        editor.show (view);
        pump (p, 500, playing);
        juce::AudioBuffer<float> buffer (2, 256);
        drawn = 0;
        for (int i = 0; i < 60; ++i)
        {
            juce::MidiBuffer midi;
            if (playing && i % 20 == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60 + i / 20, uint8_t (90)), 0);
            p.processBlock (buffer, midi);
            editor.tick (1.0f / 60.0f);
        }
        return drawn;
    };
    const int resting = pictures (Editor::View::play, false);
    check (resting >= 6 && resting <= 12, "in silence the eclipse is drawn about ten times a second (" + juce::String (resting) + ")");
    check (pictures (Editor::View::sound, true) == 0, "on another page it is not drawn at all");
    check (pictures (Editor::View::play, true) == 60, "while something sounds it follows every picture");
    eclipses.front()->setCachedComponentImage (nullptr);
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String part = argc > 1 ? argv[1] : "all";
    const juce::TemporaryFile settings (".json");
    theme::keepIn (settings.getFile());
    if (part == "samples" || part == "all")
    {
        testSamplesModes();
        testSamplesDetails();
        testClosingWhileListening();
        testSamplesInProjects();
        testOwnVoice();
        testBounce();
        testSamplesPage();
        testSpokenPage();
    }
    if (part == "studio" || part == "all")
    {
        testSimpleWindow();
        testKnobSaysWhatMovesIt();
        testUndoAndSides();
        testSaveBlendStudio();
        testSpaces();
        testPlacesKeepTheirLevelAtEveryRate();
        testStudioQuality();
    }
    if (part == "eq" || part == "all")
    {
        testEqPage();
        testSpectrum();
        testHeatmap();
        testEqTexts();
        testEqInSongs();
        testMovesPage();
        testMovesFollowTheSong();
    }
    if (part == "projects" || part == "all")
    {
        testProjectsAndSaving();
        testProjectsCarryTheirSound();
        testLfoOpensCalm();
        testRecipesAtTheEdges();
        testExportWaitsForTheSound();
        testBlendControllers();
        testFavoritesTogether();
        testSavedSoundsLifecycle();
        testBlendKeepsItsSpace();
    }
    if (part == "new" || part == "all")
    {
        testCatalogue();
        testRetiredSoundsStillOpen();
        testBrowserTabs();
        testBlendSoundsLikeItsParts();
        testOldProjectKeepsPresetEffects();
        testUserSounds();
        testFreshInstanceMatchesItsPreset();
        testEditor();
        testComputerKeyboard();
    }
    if (part == "motion" || part == "all")
    {
        testDrawingAnLfo();
        testDrawingsInBlendAndChop();
        testKnobSteps();
    }
    if (part == "themes" || part == "all")
    {
        testThemes();
        testColoursMove();
        testEclipseIsSharpOnEveryScreen();
        testHiddenEclipseRests();
        testInstantAttackIsDrawn();
    }
    if (part == "new" || part == "studio" || part == "eq" || part == "projects" || part == "samples" || part == "themes" || part == "motion")
    {
        std::printf ("\n%s: %d failures\n", failures == 0 ? "OK" : "FAILURES", failures);
        return failures == 0 ? 0 : 1;
    }
    if (part != "core" && part != "all")
    {
        std::printf ("usage: ekaterina_plugin_tests [new | studio | eq | projects | samples | themes | motion | core | all]\n");
        return 2;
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
