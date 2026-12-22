#include "Editor.h"
#include "Processor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <chrono>
#include <iostream>

namespace
{
void run (Processor& p, Editor& e, int frames, const std::vector<int>& notes)
{
    juce::AudioBuffer<float> buffer (2, 800);
    for (int i = 0; i < frames; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0)
            for (int n : notes)
                midi.addEvent (juce::MidiMessage::noteOn (1, n, juce::uint8 (100)), 0);
        p.processBlock (buffer, midi);
        e.tick (1.0f / 60.0f);
    }
}

bool save (juce::Component& c, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat png;
    return out.openedOk() && png.writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.5f), out);
}

/** Every state of the Samples page, with one voice of each kind of play. */
bool captureSamples (Processor& p, Editor& e, const juce::File& folder)
{
    bool saved = true;
    e.show (Editor::View::samples);
    for (const auto& [voice, mode, title] : std::initializer_list<std::tuple<const char*, float, const char*>> { { "Ruby", 0.0f, "Samples keys.png" }, { "Pearl Words", 1.0f, "Samples slices.png" }, { "Coral", 2.0f, "Samples chop.png" } })
    {
        p.chooseVoice (voice);
        p.setKnob ("vocalMode", mode);
        const auto limit = juce::Time::getMillisecondCounter() + 10000;
        while ((p.voiceKit() == nullptr || juce::String (p.voiceKit()->name) != voice) && juce::Time::getMillisecondCounter() < limit)
        {
            run (p, e, 1, {});
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        }
        run (p, e, 40, { mode < 1.0f ? 72 : 62 });
        saved = save (e, folder.getChildFile (title)) && saved;
        juce::AudioBuffer<float> buffer (2, 800);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        p.processBlock (buffer, off);
    }
    p.setKnob ("vocalOn", 0.0f);
    e.show (Editor::View::play);
    return saved;
}
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2)
    {
        std::cerr << "usage: ekaterina-capture output_folder [preset ...]" << std::endl;
        return 1;
    }
    const juce::File folder = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    folder.createDirectory();
    juce::StringArray names;
    for (int i = 2; i < argc; ++i)
        names.add (argv[i]);
    if (names.isEmpty())
        names.add (Processor::defaultPreset);

    Processor processor;
    processor.prepareToPlay (48000.0, 800);
    std::unique_ptr<juce::AudioProcessorEditor> made (processor.createEditor());
    auto& editor = dynamic_cast<Editor&> (*made);
    for (const auto& name : names)
    {
        processor.choosePreset (name);
        const auto limit = juce::Time::getMillisecondCounter() + 10000;
        juce::AudioBuffer<float> quiet (2, 800);
        do
        {
            juce::MidiBuffer none;
            processor.processBlock (quiet, none);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        } while ((processor.presetName() != name || ! processor.loadStatus().startsWith ("Ready")) && juce::Time::getMillisecondCounter() < limit);
        editor.show (Editor::View::play);
        run (processor, editor, 60, {});
        bool saved = save (editor, folder.getChildFile (name + " idle.png"));
        run (processor, editor, 26, { 53, 60, 64, 67, 79 });
        saved = save (editor, folder.getChildFile (name + " play.png")) && saved;
        editor.show (Editor::View::effects);
        run (processor, editor, 20, {});
        saved = save (editor, folder.getChildFile (name + " effects.png")) && saved;
        if (name == names[0])
        {
            for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> { { "filterMode", 1.0f }, { "filterCutoff", 1400.0f }, { "filterReso", 0.45f }, { "studio", 0.4f }, { "studioSource", 3.0f }, { "lfo2Shape", 5.0f } })
                processor.setKnob (id, value);
            processor.addRoute (ekaterina::Source::lfo1, 21);
            processor.addRoute (ekaterina::Source::env1, 5);
            for (const auto source : { ekaterina::Source::lfo1, ekaterina::Source::lfo2, ekaterina::Source::env1, ekaterina::Source::env2, ekaterina::Source::velocity, ekaterina::Source::wheel })
                processor.addRoute (source, 6);
            processor.addRoute (ekaterina::Source::velocity, 17);
            processor.choosePartner ("Ooh Choir");
            processor.setKnob ("mod5Amount", -0.4f);
            for (const auto& [view, title] : std::initializer_list<std::pair<Editor::View, const char*>> { { Editor::View::sound, " sound.png" }, { Editor::View::motion, " motion.png" } })
            {
                editor.show (view);
                processor.showNotice ("LFO 1 now moves Cutoff. Right-click the knob to remove it.");
                run (processor, editor, 70, { 53, 60, 64 });
                saved = save (editor, folder.getChildFile (name + title)) && saved;
            }
            editor.search ("dark");
            editor.show (Editor::View::play);
            run (processor, editor, 20, {});
            saved = save (editor, folder.getChildFile (name + " routed.png")) && saved;
            editor.search ({});
            editor.askForName();
            saved = save (editor, folder.getChildFile (name + " save.png")) && saved;
            editor.closeNameBox();
            editor.show (Editor::View::play);
        }
        juce::AudioBuffer<float> buffer (2, 800);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        processor.processBlock (buffer, off);
        if (! saved)
            return 1;
        std::cout << name << ": " << processor.loadStatus() << std::endl;
    }
    if (! captureSamples (processor, editor, folder))
        return 1;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 120; ++i)
        editor.tick (1.0f / 60.0f);
    std::cout << "animation: " << std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / 120.0 << " ms per frame" << std::endl;
    return 0;
}
