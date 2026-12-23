#include "UserSounds.h"

#include "loading/SampleLoader.h"
#include "loading/VocalLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <cmath>

namespace usersounds
{
namespace
{
constexpr double maximumSeconds = 60.0;
constexpr double loopedSeconds = 14.0;
constexpr int fallbackNote = 60;

int firstAudible (const juce::AudioBuffer<float>& b)
{
    const float threshold = 0.004f * b.getMagnitude (0, b.getNumSamples());
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < b.getNumChannels(); ++c)
            if (std::abs (b.getSample (c, i)) > threshold)
                return i;
    return 0;
}

int lastAudible (const juce::AudioBuffer<float>& b)
{
    const float threshold = 0.0008f * b.getMagnitude (0, b.getNumSamples());
    for (int i = b.getNumSamples() - 1; i > 0; --i)
        for (int c = 0; c < b.getNumChannels(); ++c)
            if (std::abs (b.getSample (c, i)) > threshold)
                return i;
    return b.getNumSamples() - 1;
}

float levelBetween (const juce::AudioBuffer<float>& b, double from, double to)
{
    const int start = int (from * b.getNumSamples());
    const int length = std::max (1, int ((to - from) * b.getNumSamples()));
    float sum = 0.0f;
    for (int c = 0; c < b.getNumChannels(); ++c)
        sum += b.getRMSLevel (c, start, std::min (length, b.getNumSamples() - start));
    return sum;
}

juce::AudioBuffer<float> sustained (const juce::AudioBuffer<float>& b, double rate)
{
    const int length = b.getNumSamples();
    const bool holds = length > int (0.6 * rate) && levelBetween (b, 0.72, 0.86) > 0.35f * levelBetween (b, 0.3, 0.5);
    const int wanted = int (loopedSeconds * rate);
    if (! holds || length >= wanted)
        return b;
    const int loopStart = int (0.35 * length);
    const int loopEnd = int (0.88 * length);
    const int fade = std::min (int (0.25 * rate), (loopEnd - loopStart) / 3);
    juce::AudioBuffer<float> out (b.getNumChannels(), wanted);
    out.clear();
    for (int c = 0; c < b.getNumChannels(); ++c)
    {
        out.copyFrom (c, 0, b, c, 0, loopEnd);
        for (int at = loopEnd - fade; at < wanted;)
        {
            const int count = std::min (loopEnd - loopStart, wanted - at);
            for (int i = 0; i < count; ++i)
            {
                const float in = i < fade ? std::sin (float (M_PI_2) * float (i) / float (fade)) : 1.0f;
                const float keep = i < fade ? std::cos (float (M_PI_2) * float (i) / float (fade)) : 0.0f;
                out.setSample (c, at + i, keep * out.getSample (c, at + i) + in * b.getSample (c, loopStart + i));
            }
            at += loopEnd - loopStart - fade;
        }
        out.applyGainRamp (c, wanted - int (2.0 * rate), int (2.0 * rate), 1.0f, 0.0f);
    }
    return out;
}

}

juce::String availableName (const juce::String& wanted)
{
    auto base = juce::File::createLegalFileName (wanted).trim().trimCharactersAtStart (" .~").substring (0, 28).trim();
    if (base.isEmpty())
        base = "Sound";
    const auto shipped = ekaterina::installedDataFolder().getChildFile ("Presets");
    auto name = base;
    for (int n = 2; folder().getChildFile (name + ".json").exists() || folder().getChildFile (name).exists() || shipped.getChildFile (name + ".json").exists(); ++n)
        name = base + " " + juce::String (n);
    return name;
}

juce::File folder() { return ekaterina::installedDataFolder().getChildFile ("User"); }

juce::File spacesFolder() { return folder().getChildFile ("Spaces"); }

juce::File voicesFolder() { return folder().getChildFile ("Voices"); }

juce::File chopsFolder() { return folder().getChildFile ("Chops"); }

Imported importVoice (const juce::File& source, const std::function<bool()>& shouldCancel)
{
    juce::String error;
    double rate = 0.0;
    const auto mono = ekaterina::readVoice (source, rate, error, shouldCancel);
    if (mono.empty())
        return { {}, error };
    if (ekaterina::analyseVocal (mono, rate, {}, "check", ekaterina::VocalCutting::notes, shouldCancel)->slices.empty())
        return { {}, "No voice found in that recording" };
    auto base = juce::File::createLegalFileName (source.getFileNameWithoutExtension()).trim().trimCharactersAtStart (" .~").substring (0, 28).trim();
    if (base.isEmpty())
        base = "Voice";
    const auto shipped = ekaterina::installedDataFolder().getChildFile ("Samples").getChildFile ("voices");
    auto name = base;
    for (int n = 2; voicesFolder().getChildFile (name).exists() || shipped.getChildFile (name).exists(); ++n)
        name = base + " " + juce::String (n);
    if (! ekaterina::saveVocal (voicesFolder().getChildFile (name), name, mono, rate, error, shouldCancel))
        return { {}, error };
    return { name, {} };
}

Imported importSpace (const juce::File& source)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));
    if (reader == nullptr)
        return { {}, "That file is not audio Ekaterina can read" };
    const double rate = reader->sampleRate;
    if (rate < 8000.0 || reader->lengthInSamples < juce::int64 (0.05 * rate))
        return { {}, "That recording is too short to be a reverb" };
    const int length = int (std::min<juce::int64> (reader->lengthInSamples, juce::int64 (20.0 * rate)));
    juce::AudioBuffer<float> raw (2, length);
    if (! reader->read (&raw, 0, length, 0, true, true))
        return { {}, "Could not decode that file" };
    if (reader->numChannels == 1)
        raw.copyFrom (1, 0, raw, 0, 0, length);
    const float peak = raw.getMagnitude (0, length);
    if (! (peak > 1.0e-4f) || ! std::isfinite (peak))
        return { {}, "That file is silent" };
    int start = 0;
    while (start < length - 1 && std::max (std::abs (raw.getSample (0, start)), std::abs (raw.getSample (1, start))) < 0.2f * peak)
        ++start;
    start = std::max (0, start - int (0.001 * rate));
    const int count = std::min (length - start, int (10.0 * rate));
    if (count < int (0.05 * rate))
        return { {}, "Leave some silence after the clap" };
    juce::AudioBuffer<float> trimmed (2, count);
    for (int c = 0; c < 2; ++c)
        trimmed.copyFrom (c, 0, raw, c, start, count);
    trimmed.applyGain (0.9f / peak);
    const int fade = std::min (count / 4, int (0.2 * rate));
    trimmed.applyGainRamp (count - fade, fade, 1.0f, 0.0f);

    if (! spacesFolder().createDirectory())
        return { {}, "Could not write to the Ekaterina folder" };
    auto base = juce::File::createLegalFileName (source.getFileNameWithoutExtension()).trim().trimCharactersAtStart (" .~").substring (0, 28).trim();
    if (base.isEmpty())
        base = "Reverb";
    auto name = base;
    for (int n = 2; spacesFolder().getChildFile (name + ".wav").exists(); ++n)
        name = base + " " + juce::String (n);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (spacesFolder().getChildFile (name + ".wav"));
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (trimmed, 0, count))
        return { {}, "Could not save the reverb" };
    return { name, {} };
}

Pitch detectPitch (const std::vector<float>& mono, double sampleRate)
{
    const int window = int (0.05 * sampleRate);
    const int longest = int (sampleRate / 40.0);
    const int shortest = std::max (2, int (sampleRate / 2200.0));
    const int available = int (mono.size()) - window - longest - 2;
    std::vector<double> found;
    for (const double place : { 0.06, 0.1, 0.15, 0.2, 0.28, 0.36, 0.45 })
    {
        const int start = std::min (int (place * double (mono.size())), int (1.5 * sampleRate * place / 0.45));
        if (available <= 0 || start >= available)
            continue;
        std::vector<double> difference (size_t (longest + 2), 1.0);
        double running = 0.0;
        for (int lag = 1; lag <= longest + 1; ++lag)
        {
            double sum = 0.0;
            for (int i = 0; i < window; i += 2)
            {
                const double d = double (mono[size_t (start + i)]) - double (mono[size_t (start + i + lag)]);
                sum += d * d;
            }
            running += sum;
            difference[size_t (lag)] = running > 0.0 ? sum * lag / running : 1.0;
        }
        for (int lag = shortest; lag <= longest; ++lag)
        {
            if (difference[size_t (lag)] > 0.15)
                continue;
            while (lag < longest && difference[size_t (lag + 1)] < difference[size_t (lag)])
                ++lag;
            const double a = difference[size_t (lag - 1)];
            const double b = difference[size_t (lag)];
            const double c = difference[size_t (lag + 1)];
            const double bend = a - 2.0 * b + c;
            found.push_back (sampleRate / (lag + (bend > 0.0 ? 0.5 * (a - c) / bend : 0.0)));
            break;
        }
    }
    if (found.size() < 3)
        return {};
    std::sort (found.begin(), found.end());
    const double middle = found[found.size() / 2];
    const auto agreeing = std::count_if (found.begin(), found.end(), [middle] (double hz) { return std::abs (12.0 * std::log2 (hz / middle)) < 0.6; });
    return { agreeing * 2 > int (found.size()), middle };
}

Imported import (const juce::File& source)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));
    if (reader == nullptr)
        return { {}, "That file is not audio Ekaterina can read" };
    if (reader->sampleRate < 8000.0 || reader->lengthInSamples < 64)
        return { {}, "That sound is too short" };
    const double rate = reader->sampleRate;
    const int channels = std::min (2, int (reader->numChannels));
    const int length = int (std::min<juce::int64> (reader->lengthInSamples, juce::int64 (maximumSeconds * rate)));
    juce::AudioBuffer<float> raw (channels, length);
    if (! reader->read (&raw, 0, length, 0, true, channels > 1))
        return { {}, "Could not decode that file" };
    const float peak = raw.getMagnitude (0, length);
    if (! (peak > 1.0e-5f) || ! std::isfinite (peak))
        return { {}, "That file is silent" };

    const int start = std::max (0, firstAudible (raw) - int (0.001 * rate));
    const int count = std::max (64, lastAudible (raw) - start + 1);
    juce::AudioBuffer<float> trimmed (channels, std::min (count, length - start));
    for (int c = 0; c < channels; ++c)
        trimmed.copyFrom (c, 0, raw, c, start, trimmed.getNumSamples());
    trimmed.applyGain (0.5f / peak);

    std::vector<float> mono (size_t (trimmed.getNumSamples()));
    for (int i = 0; i < trimmed.getNumSamples(); ++i)
        for (int c = 0; c < channels; ++c)
            mono[size_t (i)] += trimmed.getSample (c, i) / float (channels);
    const auto pitch = detectPitch (mono, rate);
    const double exact = pitch.found ? 69.0 + 12.0 * std::log2 (pitch.hz / 440.0) : double (fallbackNote);
    const int root = std::clamp (int (std::lround (exact)), 0, 127);
    const auto audio = sustained (trimmed, rate);

    const auto name = availableName (source.getFileNameWithoutExtension());
    const auto place = folder().getChildFile (name);
    if (! place.createDirectory())
        return { {}, "Could not write to the Ekaterina folder" };
    const auto file = place.getChildFile ("sound.wav");
    file.deleteFile();
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
            return { {}, "Could not save the sound" };
    }
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
        return { {}, "Could not save the sound" };

    auto zone = std::make_unique<juce::DynamicObject>();
    zone->setProperty ("file", "sound.wav");
    zone->setProperty ("root", root);
    zone->setProperty ("cents", 100.0 * (double (root) - exact));
    zone->setProperty ("lowNote", 0);
    zone->setProperty ("highNote", 127);
    zone->setProperty ("lowVelocity", 1);
    zone->setProperty ("highVelocity", 127);
    zone->setProperty ("bytes", juce::int64 (data.getSize()));
    zone->setProperty ("sha256", juce::SHA256 (data).toHexString());
    auto map = std::make_unique<juce::DynamicObject>();
    map->setProperty ("name", name);
    map->setProperty ("zones", juce::Array<juce::var> { juce::var (zone.release()) });

    auto preset = juce::JSON::parse (R"({"category":"Mine","parameters":{"release":0.6,"dynamics":0.4,"space":0.25,"spaceLength":3.5},
        "patch":{"eq":{"highpassHz":30},"reverb":{"mix":0.25,"decay":3.5,"predelayMs":20,"dampingHz":6000,"size":1.3,"modulation":0.8,"lowCutHz":220}}})");
    preset.getDynamicObject()->setProperty ("name", name);
    preset.getDynamicObject()->setProperty ("description", pitch.found ? "Your sound, tuned to the keyboard" : "Your sound, set the root by ear");
    preset.getDynamicObject()->setProperty ("samples", name + "/map.json");
    if (! place.getChildFile ("map.json").replaceWithText (juce::JSON::toString (juce::var (map.release())))
        || ! folder().getChildFile (name + ".json").replaceWithText (juce::JSON::toString (preset)))
        return { {}, "Could not save the sound" };
    return { name, {} };
}

int rootNote (const juce::String& name)
{
    const auto map = juce::JSON::parse (folder().getChildFile (name).getChildFile ("map.json").loadFileAsString());
    const auto* zones = map["zones"].getArray();
    return zones != nullptr && ! zones->isEmpty() ? int (zones->getReference (0)["root"]) : -1;
}

bool setRootNote (const juce::String& name, int note)
{
    const auto file = folder().getChildFile (name).getChildFile ("map.json");
    auto map = juce::JSON::parse (file.loadFileAsString());
    auto* zones = map["zones"].getArray();
    if (zones == nullptr || zones->isEmpty() || note < 0 || note > 127)
        return false;
    zones->getReference (0).getDynamicObject()->setProperty ("root", note);
    return file.replaceWithText (juce::JSON::toString (map));
}
}
