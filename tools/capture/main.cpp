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
    std::vector<std::tuple<juce::String, float, const char*>> pages { { "Ruby", 0.0f, "Samples keys.png" }, { "Pearl Words", 1.0f, "Samples slices.png" }, { "Coral", 2.0f, "Samples chop.png" } };
    if (const auto& first = p.voiceList().front(); first.isSpoken())
        pages.emplace_back (first.name, 1.0f, "Samples spoken.png");
    for (const auto& [voice, mode, title] : pages)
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

void wear (Processor& p, Editor& e, theme::Name name)
{
    if (theme::isPlain() && name == theme::Name::original)
        return;
    theme::choose (name);
    for (int i = 0; i < 14; ++i)
    {
        run (p, e, 1, {});
        juce::Thread::sleep (45);
    }
}

/** Every theme with the settings open, and two of the busiest pages in it. */
bool captureThemes (Processor& p, Editor& e, const juce::File& folder)
{
    bool saved = true;
    for (int i = 0; i < theme::count; ++i)
    {
        const juce::String title ("Theme " + juce::String (theme::names[size_t (i)]));
        e.show (Editor::View::play);
        e.showSettings (true);
        run (p, e, 1, { 53, 60, 64, 67, 79 });
        wear (p, e, theme::Name (i));
        saved = save (e, folder.getChildFile (title + " play.png")) && saved;
        const auto start = std::chrono::steady_clock::now();
        for (int k = 0; k < 60; ++k)
            e.tick (1.0f / 60.0f);
        std::cout << title << ": " << std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / 60.0 << " ms per frame" << std::endl;
        e.showSettings (false);
        for (const auto& [view, name] : std::initializer_list<std::pair<Editor::View, const char*>> { { Editor::View::sound, " sound.png" }, { Editor::View::samples, " samples.png" }, { Editor::View::effects, " effects.png" }, { Editor::View::motion, " motion.png" }, { Editor::View::eq, " eq.png" } })
        {
            e.show (view);
            run (p, e, view == Editor::View::eq ? 40 : 4, {});
            saved = save (e, folder.getChildFile (title + name)) && saved;
        }
    }
    e.show (Editor::View::play);
    wear (p, e, theme::Name::original);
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
    wear (processor, editor, theme::Name::original);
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
            for (const auto* id : { "halfTime", "echo", "pump", "drive" })
                processor.setKnob (id, juce::String (id) == "halfTime" ? 1.0f : 0.35f);
            run (processor, editor, 50, { 53, 60, 64 });
            saved = save (editor, folder.getChildFile (name + " half-time.png")) && saved;
            for (const auto* id : { "halfTime", "echo", "pump", "drive" })
                processor.setKnob (id, 0.0f);
            editor.show (Editor::View::moves);
            run (processor, editor, 2, {});
            saved = save (editor, folder.getChildFile (name + " moves empty.png")) && saved;
            processor.setMoveLane (ekaterina::MoveKind::underwater, { { 0, 8, true }, { 32, 40, false } });
            processor.setMoveLane (ekaterina::MoveKind::fullReverb, { { 0, 4, true }, { 40, 41, true } });
            run (processor, editor, 2, { 53, 60, 64 });
            saved = save (editor, folder.getChildFile (name + " moves.png")) && saved;
            for (const auto kind : { ekaterina::MoveKind::underwater, ekaterina::MoveKind::fullReverb })
                processor.setMoveLane (kind, {});
            editor.show (Editor::View::eq);
            run (processor, editor, 50, { 41, 53, 60, 64 });
            saved = save (editor, folder.getChildFile (name + " eq off.png")) && saved;
            for (const auto& preset : EqPreset::all())
            {
                preset.apply (processor);
                run (processor, editor, 50, { 41, 53, 60, 64 });
                saved = save (editor, folder.getChildFile (name + " eq " + preset.name + ".png")) && saved;
            }
            EqPreset { "Mute", { { "eq3Freq", 880.0f }, { "eq3Gain", -30.0f }, { "eq3Q", 12.0f }, { "eq5Freq", 3000.0f }, { "eq5Gain", -30.0f }, { "eq2Gain", -30.0f }, { "eq2Freq", 60.0f } } }.apply (processor);
            run (processor, editor, 40, { 41, 53, 60, 64 });
            saved = save (editor, folder.getChildFile (name + " eq muted.png")) && saved;
            editor.show (Editor::View::motion);
            run (processor, editor, 20, {});
            saved = save (editor, folder.getChildFile (name + " fresh motion.png")) && saved;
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
            processor.setKnob ("lfo1Sync", 1.0f);
            processor.setKnob ("lfo1Fade", 1.0f);
            processor.setWave (0, { 0, { { 0.0f, -1.0f, 0.4f }, { 0.25f, 1.0f, -0.5f }, { 0.25f, -0.5f, 0.0f }, { 0.5f, 0.5f, 0.0f }, { 0.75f, 0.5f, 0.6f }, { 1.0f, -1.0f, 0.0f } } });
            editor.show (Editor::View::motion);
            run (processor, editor, 20, {});
            saved = save (editor, folder.getChildFile (name + " drawn.png")) && saved;
            processor.setWave (0, {});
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
    if (! captureSamples (processor, editor, folder) || ! captureThemes (processor, editor, folder))
        return 1;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 120; ++i)
        editor.tick (1.0f / 60.0f);
    std::cout << "animation: " << std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / 120.0 << " ms per frame" << std::endl;
    return 0;
}
