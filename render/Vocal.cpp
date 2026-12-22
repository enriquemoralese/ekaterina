#include "Engine.h"
#include "Vocal.h"
#include "loading/VocalLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

namespace
{
constexpr double rate = 48000.0;
constexpr int block = 256;

int fail (const juce::String& message)
{
    std::cerr << "error: " << message << std::endl;
    return 1;
}

juce::var number (double x, double grain = 1000.0) { return std::round (x * grain) / grain; }

juce::var describe (const ekaterina::VocalKit& kit)
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("rate", kit.rate);
    root->setProperty ("key", kit.key);
    root->setProperty ("scale", kit.scale);
    juce::Array<juce::var> slices;
    for (const auto& s : kit.slices)
    {
        auto one = std::make_unique<juce::DynamicObject>();
        one->setProperty ("name", juce::String (s.name));
        one->setProperty ("start", s.start);
        one->setProperty ("end", s.end);
        one->setProperty ("root", number (double (s.root)));
        one->setProperty ("melody", s.melody);
        one->setProperty ("gain", number (double (s.gain)));
        one->setProperty ("loopStart", s.loopStart);
        one->setProperty ("loopEnd", s.loopEnd);
        slices.add (juce::var (one.release()));
    }
    root->setProperty ("slices", slices);
    juce::Array<juce::var> marks;
    for (const auto& m : kit.marks)
        marks.add (juce::Array<juce::var> { m.at, number (double (m.midi)) });
    root->setProperty ("marks", marks);
    return juce::var (root.release());
}
}

int main (int argc, char* argv[])
{
    if (argc < 3)
        return fail ("usage: ekaterina-vocal (kit folder | audio file) [--phrases] (--describe | --out o.wav [--seconds 4] [--bpm 124] [--note midi,from,to[,velocity] ...] [--set id=value ...])");
    const auto source = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]));
    juce::String error;
    std::unique_ptr<ekaterina::VocalKit> kit;
    const auto began = std::chrono::steady_clock::now();
    if (source.isDirectory())
        kit = ekaterina::loadVocal (source, error);
    else
    {
        double sourceRate = 0.0;
        const auto mono = ekaterina::readVoice (source, sourceRate, error);
        if (! mono.empty())
            kit = ekaterina::analyseVocal (mono, sourceRate, {}, source.getFileNameWithoutExtension().toStdString(),
                                            argc > 2 && juce::String (argv[2]) == "--phrases" ? ekaterina::VocalCutting::phrases : ekaterina::VocalCutting::notes);
    }
    if (kit == nullptr)
        return fail (error);
    const double loading = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - began).count();

    ekaterina::VocalPlayer player;
    player.prepare (rate);
    std::vector<ekaterina::MidiEvent> events;
    juce::File output;
    double seconds = 4.0;
    double bpm = 124.0;
    for (int i = 2; i < argc; ++i)
    {
        const juce::String key (argv[i]);
        if (key == "--describe")
        {
            std::cout << juce::JSON::toString (describe (*kit), true) << std::endl;
            return 0;
        }
        if (key == "--phrases")
            continue;
        if (i + 1 >= argc)
            return fail ("missing value for " + key);
        const auto value = juce::String::fromUTF8 (argv[++i]);
        const auto parts = juce::StringArray::fromTokens (value, ",", {});
        if (key == "--out")
            output = juce::File::getCurrentWorkingDirectory().getChildFile (value);
        else if (key == "--seconds")
            seconds = std::clamp (value.getDoubleValue(), 0.1, 600.0);
        else if (key == "--bpm")
            bpm = value.getDoubleValue();
        else if (key == "--note" && parts.size() >= 3)
        {
            const auto note = uint8_t (juce::jlimit (0, 127, parts[0].getIntValue()));
            const auto velocity = uint8_t (parts.size() > 3 ? juce::jlimit (1, 127, parts[3].getIntValue()) : 100);
            events.push_back ({ int (parts[1].getDoubleValue() * rate), 0x90, note, velocity });
            events.push_back ({ int (parts[2].getDoubleValue() * rate), 0x80, note, 0 });
        }
        else if (key == "--set" && value.contains ("="))
        {
            const auto id = value.upToFirstOccurrenceOf ("=", false, false);
            const auto found = std::find_if (ekaterina::vocalDescriptions.begin(), ekaterina::vocalDescriptions.end(), [&id] (const auto& d) { return id == d.id; });
            if (found == ekaterina::vocalDescriptions.end())
                return fail ("unknown setting: " + id);
            player.set (size_t (found - ekaterina::vocalDescriptions.begin()), value.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
        }
        else
            return fail ("unknown option: " + key);
    }
    if (output == juce::File())
        return fail ("--out or --describe is needed");
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.sample < b.sample; });

    player.setKit (kit.get());
    player.setTransport (bpm, 0.0, false);
    const int total = int (seconds * rate);
    juce::AudioBuffer<float> buffer (2, total);
    size_t next = 0;
    const auto started = std::chrono::steady_clock::now();
    for (int at = 0; at < total; at += block)
    {
        const int count = std::min (block, total - at);
        std::vector<ekaterina::MidiEvent> now;
        while (next < events.size() && events[next].sample < at + count)
        {
            now.push_back (events[next++]);
            now.back().sample -= at;
        }
        player.process (buffer.getWritePointer (0, at), buffer.getWritePointer (1, at), count, now.data(), int (now.size()));
    }
    const double cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - started).count() / seconds;
    output.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (output);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (32));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, total))
        return fail ("could not write " + output.getFullPathName());
    std::cout << "loaded in " << juce::String (loading, 1) << " ms, " << kit->slices.size() << " cuts, CPU " << juce::String (100.0 * cpu, 2) << " %" << std::endl;
    return 0;
}
