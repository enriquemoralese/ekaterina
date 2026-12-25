#include "VocalLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>

namespace ekaterina
{
namespace
{
constexpr int pieceLength = 1 << 18;

bool cancelled (const std::function<bool()>& shouldCancel) { return shouldCancel != nullptr && shouldCancel(); }
}

VocalInfo readVocalInfo (const juce::File& folder)
{
    const auto json = juce::JSON::parse (folder.getChildFile ("map.json").loadFileAsString());
    if (! json["audio"].isString() || ! folder.getChildFile (json["audio"].toString()).existsAsFile())
        return {};
    return { json["name"].toString(), json["kind"].toString(), json["description"].toString(), folder };
}

std::vector<float> readVoice (const juce::File& file, double& rate, juce::String& error, const std::function<bool()>& shouldCancel)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->numChannels < 1 || reader->sampleRate < 16000.0 || reader->sampleRate > 200000.0)
    {
        error = "That file is not audio Ekaterina can read";
        return {};
    }
    rate = reader->sampleRate;
    if (reader->lengthInSamples < juce::int64 (0.05 * rate))
    {
        error = "That recording is too short";
        return {};
    }
    const int length = int (std::min (reader->lengthInSamples, juce::int64 (longestVoice * rate)));
    juce::AudioBuffer<float> raw (2, length);
    for (int at = 0; at < length; at += pieceLength)
        if (cancelled (shouldCancel) || ! reader->read (&raw, at, std::min (pieceLength, length - at), at, true, true))
        {
            error = "Could not decode that file";
            return {};
        }
    std::vector<float> mono (size_t (length), 0.0f);
    const float* left = raw.getReadPointer (0);
    const float* right = raw.getReadPointer (reader->numChannels > 1 ? 1 : 0);
    for (int i = 0; i < length; ++i)
        mono[size_t (i)] = 0.5f * (left[i] + right[i]);
    if (! std::all_of (mono.begin(), mono.end(), [] (float x) { return std::isfinite (x); }))
    {
        error = "That recording is damaged";
        return {};
    }
    const auto [low, high] = std::minmax_element (mono.begin(), mono.end());
    if (! (std::max (-*low, *high) > 1.0e-4f))
    {
        error = "That recording is silent";
        return {};
    }
    return mono;
}

std::unique_ptr<VocalKit> loadVocal (const juce::File& folder, juce::String& error, const std::function<bool()>& shouldCancel)
{
    const auto info = readVocalInfo (folder);
    if (info.name.isEmpty())
    {
        error = "That voice is no longer there";
        return nullptr;
    }
    const auto json = juce::JSON::parse (folder.getChildFile ("map.json").loadFileAsString());
    double rate = 0.0;
    const auto mono = readVoice (folder.getChildFile (json["audio"].toString()), rate, error, shouldCancel);
    if (mono.empty())
        return nullptr;
    std::vector<VocalCut> cuts;
    if (const auto* list = json["cuts"].getArray())
        for (const auto& c : *list)
            cuts.push_back ({ int (c["start"]), int (c["end"]), c["name"].toString().toStdString() });
    auto kit = analyseVocal (mono, rate, cuts, info.name.toStdString(), json["cutting"].toString() == "phrases" ? VocalCutting::phrases : VocalCutting::notes, shouldCancel);
    if (kit->slices.empty())
    {
        error = "No voice found in that recording";
        return nullptr;
    }
    if (info.isSpoken())
        leaveSpoken (*kit);
    return kit;
}

bool saveVocal (const juce::File& folder, const juce::String& name, const std::vector<float>& mono, double rate, juce::String& error, const std::function<bool()>& shouldCancel)
{
    error = "Could not write to the Ekaterina folder";
    if (folder.exists() || ! folder.createDirectory())
        return false;
    const auto [low, high] = std::minmax_element (mono.begin(), mono.end());
    const float peak = std::max (-*low, *high);
    juce::AudioBuffer<float> buffer (1, int (mono.size()));
    buffer.copyFrom (0, 0, mono.data(), int (mono.size()));
    if (peak > 0.98f)
        buffer.applyGain (0.98f / peak);
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (folder.getChildFile ("voice.flac"));
    auto writer = flac.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
    bool written = writer != nullptr;
    for (int at = 0; at < buffer.getNumSamples() && written; at += pieceLength)
        written = ! cancelled (shouldCancel) && writer->writeFromAudioSampleBuffer (buffer, at, std::min (pieceLength, buffer.getNumSamples() - at));
    if (! written)
    {
        writer.reset();
        stream.reset();
        folder.deleteRecursively();
        return false;
    }
    writer.reset();
    auto map = std::make_unique<juce::DynamicObject>();
    map->setProperty ("name", name);
    map->setProperty ("kind", "Mine");
    map->setProperty ("description", "Your recording");
    map->setProperty ("audio", "voice.flac");
    if (! folder.getChildFile ("map.json").replaceWithText (juce::JSON::toString (juce::var (map.release()))))
    {
        folder.deleteRecursively();
        return false;
    }
    error.clear();
    return true;
}
}
