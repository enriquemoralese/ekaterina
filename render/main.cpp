#include "Blend.h"
#include "Denormals.h"
#include "Engine.h"
#include "Reverb.h"
#include "loading/SampleLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <chrono>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
struct Options
{
    juce::File preset;
    juce::File midi;
    juce::File output;
    juce::File samples = ekaterina::installedDataFolder().getChildFile ("Samples");
    double rate = 48000.0;
    int block = 256;
    double maxTail = 40.0;
    bool dry = false;
    bool impulseResponse = false;
    juce::File colorInput;
    juce::File space;
    juce::File presets;
    std::vector<std::pair<juce::String, float>> settings;
    ekaterina::SampleFormat format = ekaterina::SampleFormat::int16;
};

int fail (const juce::String& message)
{
    std::cerr << "error: " << message << std::endl;
    return 1;
}

juce::File argumentPath (const juce::String& text)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (text);
}

bool readOptions (const juce::StringArray& args, Options& o, juce::String& error)
{
    for (int i = 1; i < args.size(); ++i)
    {
        const auto& key = args[i];
        if (key == "--dry")
        {
            o.dry = true;
            continue;
        }
        if (key == "--impulse-response")
        {
            o.impulseResponse = true;
            continue;
        }
        if (i + 1 >= args.size())
        {
            error = "missing value for " + key;
            return false;
        }
        const auto value = args[++i];
        if (key == "--preset") o.preset = argumentPath (value);
        else if (key == "--color-input") o.colorInput = argumentPath (value);
        else if (key == "--presets") o.presets = argumentPath (value);
        else if (key == "--midi") o.midi = argumentPath (value);
        else if (key == "--out") o.output = argumentPath (value);
        else if (key == "--space") o.space = argumentPath (value);
        else if (key == "--set")
        {
            const auto id = value.upToFirstOccurrenceOf ("=", false, false);
            const auto index = ekaterina::indexOf (std::string_view (id.toRawUTF8()));
            if (index >= ekaterina::parameterDescriptions.size() || ! value.contains ("="))
            {
                error = "--set needs a known parameter: " + value;
                return false;
            }
            const auto& range = ekaterina::parameterDescriptions[index].range;
            o.settings.emplace_back (id, std::clamp (value.fromFirstOccurrenceOf ("=", false, false).getFloatValue(), range.minimum, range.maximum));
        }
        else if (key == "--samples") o.samples = argumentPath (value);
        else if (key == "--rate") o.rate = value.getDoubleValue();
        else if (key == "--block") o.block = value.getIntValue();
        else if (key == "--sample-format")
        {
            if (value == "int16") o.format = ekaterina::SampleFormat::int16;
            else if (value == "float32") o.format = ekaterina::SampleFormat::float32;
            else
            {
                error = "sample format must be int16 or float32";
                return false;
            }
        }
        else
        {
            error = "unknown option " + key;
            return false;
        }
    }
    if (o.preset == juce::File() || (o.midi == juce::File() && ! o.impulseResponse && o.colorInput == juce::File()) || o.output == juce::File())
    {
        error = "usage: ekaterina-render --preset p.json (--midi m.mid | --impulse-response | --color-input in.wav) --out o.wav [--samples dir] [--rate 48000] [--block 256] [--sample-format int16|float32] [--dry] [--space ir.flac] [--presets folder of the blended sound] [--set parameter=value ...]";
        return false;
    }
    if (o.rate < 8000.0 || o.rate > 384000.0 || o.block < 1 || o.block > 8192)
    {
        error = "sample rate or block size out of range";
        return false;
    }
    return true;
}

std::vector<ekaterina::MidiEvent> readEvents (const juce::File& file, double rate, juce::String& error)
{
    std::vector<ekaterina::MidiEvent> events;
    juce::FileInputStream stream (file);
    juce::MidiFile midi;
    if (! stream.openedOk() || ! midi.readFrom (stream))
    {
        error = "could not read the MIDI file: " + file.getFullPathName();
        return events;
    }
    midi.convertTimestampTicksToSeconds();
    juce::MidiMessageSequence all;
    for (int t = 0; t < midi.getNumTracks(); ++t)
        all.addSequence (*midi.getTrack (t), 0.0);
    all.sort();
    for (const auto* h : all)
    {
        const auto& m = h->message;
        if (m.getRawDataSize() < 1 || m.getRawDataSize() > 3 || m.isSysEx() || m.isMetaEvent())
            continue;
        const auto* d = m.getRawData();
        ekaterina::MidiEvent e;
        e.sample = int (std::llround (m.getTimeStamp() * rate));
        e.status = d[0];
        e.data1 = m.getRawDataSize() > 1 ? d[1] : 0;
        e.data2 = m.getRawDataSize() > 2 ? d[2] : 0;
        events.push_back (e);
    }
    return events;
}
}

/** The space a sound asks for with its Reverb Type, as the plugin loads it. */
std::unique_ptr<ekaterina::SpaceKernel> spaceOf (ekaterina::Engine& engine, const Options& o)
{
    const int type = juce::roundToInt (engine.parameters.get (ekaterina::Extra::spaceType));
    const int place = juce::roundToInt (engine.parameters.get (ekaterina::Extra::spacePlace));
    const auto name = ekaterina::shippedSpaceFile (type, place);
    if (name.isEmpty())
        return nullptr;
    return ekaterina::loadSpace (o.samples.getChildFile ("spaces").getChildFile (name), o.rate, juce::String (ekaterina::parameterById (engine.parameters, "spaceLength")->load(), 1).getFloatValue(), place > 0);
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double rate)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (32));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
}

int renderImpulseResponse (const Options& o, const ekaterina::Patch& patch)
{
    auto settings = patch.reverb;
    settings.mix = 1.0f;
    ekaterina::Reverb reverb;
    reverb.prepare (o.rate);
    reverb.configure (settings);
    const int total = int ((std::max (1.0f, settings.decay) * 1.5f + 1.0f) * o.rate);
    juce::AudioBuffer<float> buffer (2, total);
    buffer.clear();
    std::vector<float> left (size_t (o.block));
    std::vector<float> right (size_t (o.block));
    double processSeconds = 0.0;
    for (int start = 0; start < total; start += o.block)
    {
        const int n = std::min (o.block, total - start);
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        if (start == 0)
            left[0] = 1.0f;
        const auto t0 = std::chrono::steady_clock::now();
        reverb.process (left.data(), right.data(), n);
        processSeconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        if (start == 0)
            left[0] -= 1.0f;
        buffer.copyFrom (0, start, left.data(), n);
        buffer.copyFrom (1, start, right.data(), n);
    }
    if (! writeWav (o.output, buffer, o.rate))
        return fail ("could not write " + o.output.getFullPathName());
    std::cout << "{\"out\": \"" << o.output.getFullPathName() << "\", \"seconds\": " << total / o.rate
              << ", \"cpu_one_core\": " << processSeconds / (total / o.rate) << "}" << std::endl;
    return 0;
}

int renderColor (const Options& o, const ekaterina::Patch& patch)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (o.colorInput));
    if (reader == nullptr)
        return fail ("could not read " + o.colorInput.getFullPathName());
    const int total = int (reader->lengthInSamples);
    juce::AudioBuffer<float> buffer (2, total);
    reader->read (&buffer, 0, total, 0, true, true);
    ekaterina::Degrade degrade;
    ekaterina::Amp amp;
    const bool useDegrade = ekaterina::Degrade::enabled (patch.degrade);
    const bool useAmp = ekaterina::Amp::enabled (patch.amp);
    if (useDegrade)
        degrade.configure (patch.degrade, o.rate);
    if (useAmp)
        amp.configure (patch.amp, o.rate);
    double processSeconds = 0.0;
    const ekaterina::DenormalGuard denormals;
    for (int start = 0; start < total; start += o.block)
    {
        const int n = std::min (o.block, total - start);
        auto* l = buffer.getWritePointer (0, start);
        auto* r = buffer.getWritePointer (1, start);
        const auto t0 = std::chrono::steady_clock::now();
        if (useAmp)
            amp.process (l, r, n);
        if (useDegrade)
            degrade.process (l, r, n);
        processSeconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    }
    if (! writeWav (o.output, buffer, o.rate))
        return fail ("could not write " + o.output.getFullPathName());
    std::cout << "{\"out\": \"" << o.output.getFullPathName() << "\", \"seconds\": " << total / o.rate
              << ", \"cpu_one_core\": " << processSeconds / (total / o.rate)
              << ", \"amp_makeup_db\": " << patch.amp.makeupDb << ", \"degrade_makeup_db\": " << patch.degrade.makeupDb << "}" << std::endl;
    return 0;
}

int main (int argc, char* argv[])
{
    juce::StringArray args (argv, argc);
    Options o;
    juce::String error;
    if (! readOptions (args, o, error))
        return fail (error);

    const auto loadStart = std::chrono::steady_clock::now();
    const auto chosen = [&o] (const char* id)
    {
        float value = -1.0f;
        for (const auto& [name, v] : o.settings)
            if (name == id)
                value = v;
        return value;
    };
    const int studio = chosen ("studio") > 0.0f && chosen ("studioSource") >= 0.0f ? juce::roundToInt (chosen ("studioSource")) : ekaterina::studioFromPreset;
    auto loaded = ekaterina::loadPreset (o.preset, o.samples, o.format, {}, o.samples, studio);
    const double loadSeconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - loadStart).count();
    if (loaded.program == nullptr)
        return fail (loaded.error);
    if (o.impulseResponse)
        return renderImpulseResponse (o, loaded.program->patch);
    if (o.colorInput != juce::File())
        return renderColor (o, loaded.program->patch);

    auto events = readEvents (o.midi, o.rate, error);
    if (error.isNotEmpty())
        return fail (error);

    ekaterina::Blend blend;
    ekaterina::LoadedProgram partner;
    if (loaded.partner.isNotEmpty() && ! o.dry)
    {
        const auto folder = o.presets != juce::File() ? o.presets : o.preset.getParentDirectory();
        partner = ekaterina::loadPreset (folder.getChildFile (loaded.partner + ".json"), o.samples, o.format, {}, o.samples, ekaterina::studioFromPreset);
        if (partner.program == nullptr)
            return fail ("the blended sound cannot be read: " + partner.error);
        for (const auto& [id, value] : partner.parameters)
            ekaterina::parameterById (blend.second.parameters, id.toStdString())->store (value);
        for (size_t i = 0; i < blend.second.waves.size(); ++i)
            blend.second.waves[i].set (partner.waves[i]);
    }

    ekaterina::Engine engine;
    for (const auto& [id, value] : loaded.parameters)
        ekaterina::parameterById (engine.parameters, id.toStdString())->store (value);
    for (const auto& [id, value] : o.settings)
        ekaterina::parameterById (engine.parameters, id.toStdString())->store (value);
    for (size_t i = 0; i < engine.waves.size(); ++i)
        engine.waves[i].set (loaded.waves[i]);
    std::unique_ptr<ekaterina::SpaceKernel> space;
    if (o.space != juce::File())
    {
        space = ekaterina::loadSpace (o.space, o.rate, chosen ("spaceLength"), false);
        if (space == nullptr)
            return fail ("could not read the space " + o.space.getFullPathName());
    }
    else
        space = spaceOf (engine, o);
    if (space != nullptr)
        engine.setSpace (space.get());
    engine.prepare (o.rate);
    engine.setEffectsBypassed (o.dry);
    engine.publishProgram (loaded.program.get());
    std::unique_ptr<ekaterina::SpaceKernel> partnerSpace;
    if (partner.program != nullptr)
    {
        if (partner.spaceFile.isNotEmpty())
            return fail ("the blended sound uses a reverb of the user, which only the plugin can find");
        partnerSpace = spaceOf (blend.second, o);
        if (partnerSpace != nullptr)
            blend.second.setSpace (partnerSpace.get());
        blend.prepare (o.rate, size_t (o.block));
        blend.second.publishProgram (partner.program.get());
    }

    const int lastEvent = events.empty() ? 0 : events.back().sample;
    const int maximum = lastEvent + int (o.maxTail * o.rate);
    const int silenceNeeded = int (2.0 * o.rate);
    std::vector<float> left;
    std::vector<float> right;
    std::vector<float> blockLeft (size_t (o.block));
    std::vector<float> blockRight (size_t (o.block));
    std::vector<ekaterina::MidiEvent> inBlock;
    inBlock.reserve (events.size());

    size_t next = 0;
    int silence = 0;
    double processSeconds = 0.0;
    double idleSeconds = 0.0;
    int idleSamples = 0;
    for (int start = 0; start < maximum; start += o.block)
    {
        inBlock.clear();
        while (next < events.size() && events[next].sample < start + o.block)
        {
            auto e = events[next++];
            e.sample -= start;
            inBlock.push_back (e);
        }
        const auto t0 = std::chrono::steady_clock::now();
        engine.process (blockLeft.data(), blockRight.data(), o.block, inBlock.data(), int (inBlock.size()));
        blend.process (engine, blockLeft.data(), blockRight.data(), o.block, inBlock.data(), inBlock.size(), partner.program != nullptr);
        const double spent = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        processSeconds += spent;
        if (engine.isIdle() && (partner.program == nullptr || blend.second.isIdle()))
        {
            idleSeconds += spent;
            idleSamples += o.block;
        }
        float blockPeak = 0.0f;
        for (int i = 0; i < o.block; ++i)
            blockPeak = std::max ({ blockPeak, std::abs (blockLeft[size_t (i)]), std::abs (blockRight[size_t (i)]) });
        left.insert (left.end(), blockLeft.begin(), blockLeft.end());
        right.insert (right.end(), blockRight.begin(), blockRight.end());
        silence = blockPeak < 1.0e-5f ? silence + o.block : 0;
        if (start > lastEvent && silence >= silenceNeeded)
            break;
    }

    const auto total = int (left.size()) - std::max (0, silence - int (0.5 * o.rate));
    juce::AudioBuffer<float> buffer (2, total);
    buffer.copyFrom (0, 0, left.data(), total);
    buffer.copyFrom (1, 0, right.data(), total);

    o.output.getParentDirectory().createDirectory();
    o.output.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (o.output);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (o.rate).withNumChannels (2).withBitsPerSample (24));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, total))
        return fail ("could not write " + o.output.getFullPathName());
    writer.reset();

    const double audioSeconds = total / o.rate;
    const double renderedSeconds = double (left.size()) / o.rate;
    const double idleAudioSeconds = idleSamples / o.rate;
    std::cout << "{\"out\": \"" << o.output.getFullPathName() << "\", \"seconds\": " << audioSeconds
              << ", \"peak_dbfs\": " << juce::Decibels::gainToDecibels (buffer.getMagnitude (0, total), -200.0f)
              << ", \"cpu_one_core\": " << (processSeconds - idleSeconds) / std::max (renderedSeconds - idleAudioSeconds, 1e-9)
              << ", \"cpu_silence_one_core\": " << (idleAudioSeconds > 0.1 ? idleSeconds / idleAudioSeconds : -1.0)
              << ", \"ram_samples_mb\": " << double (loaded.samples != nullptr ? loaded.samples->bytes() : 0) / 1.0e6
              << ", \"load_seconds\": " << loadSeconds << "}" << std::endl;
    return 0;
}
