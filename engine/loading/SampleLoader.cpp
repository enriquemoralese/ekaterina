#include "SampleLoader.h"

#include "../Color.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace ekaterina
{
namespace
{
bool dataIsIntact (const juce::MemoryBlock& data, const juce::var& zone, const char* bytesKey = "bytes", const char* hashKey = "sha256")
{
    if (! zone.hasProperty (bytesKey) || ! zone.hasProperty (hashKey))
        return false;
    if (static_cast<juce::int64> (data.getSize()) != static_cast<juce::int64> (zone[bytesKey]))
        return false;
    return juce::SHA256 (data).toHexString() == zone[hashKey].toString();
}

struct Decoded
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 0.0;
};

juce::String decodeFile (const juce::File& file, const juce::var& z, const char* bytesKey, const char* hashKey, Decoded& out)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data) || ! dataIsIntact (data, z, bytesKey, hashKey))
        return "sample file incomplete, damaged or missing its checksum in the map: " + file.getFullPathName();

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::make_unique<juce::MemoryInputStream> (data, false)));
    if (reader == nullptr)
        return "could not read: " + file.getFullPathName();
    if (reader->lengthInSamples < 1 || reader->lengthInSamples > std::numeric_limits<int>::max() || reader->sampleRate < 8000.0
        || reader->numChannels < 1 || reader->numChannels > 2)
        return "unsupported format: " + file.getFullPathName();

    const auto length = static_cast<int> (reader->lengthInSamples);
    const int channels = int (reader->numChannels);
    out.buffer.setSize (channels, length);
    out.buffer.clear();
    out.sampleRate = reader->sampleRate;
    if (! reader->read (&out.buffer, 0, length, 0, true, channels > 1))
        return "could not decode: " + file.getFullPathName();
    return {};
}

juce::String validateZone (const juce::var& z)
{
    for (const auto* field : { "file", "root", "lowNote", "highNote", "lowVelocity", "highVelocity" })
        if (! z.hasProperty (field))
            return "zone without field " + juce::String (field);
    const int root = z["root"];
    const int lowNote = z["lowNote"];
    const int highNote = z["highNote"];
    const int lowVelocity = z["lowVelocity"];
    const int highVelocity = z["highVelocity"];
    if (root < 0 || root > 127 || lowNote < 0 || highNote > 127 || lowNote > highNote)
        return "zone with notes out of range: " + z["file"].toString();
    if (lowVelocity < 1 || highVelocity > 127 || lowVelocity > highVelocity)
        return "zone with velocities out of range: " + z["file"].toString();
    return {};
}

juce::String loadZone (const juce::File& map, const juce::var& z, SampleFormat format, SampleZone& target)
{
    Decoded main;
    if (auto problem = decodeFile (map.getSiblingFile (z["file"].toString()), z, "bytes", "sha256", main); problem.isNotEmpty())
        return problem;
    const auto gainDb = double (z.getProperty ("gainDb", 0.0));

    if (z.hasProperty ("sideFile"))
    {
        Decoded side;
        const auto sideFile = map.getSiblingFile (z["sideFile"].toString());
        if (auto problem = decodeFile (sideFile, z, "sideBytes", "sideSha256", side); problem.isNotEmpty())
            return problem;
        const int decimation = int (z.getProperty ("sideDecimation", 0));
        if (main.buffer.getNumChannels() != 1 || side.buffer.getNumChannels() != 1 || decimation < 1 || decimation > 4
            || std::abs (main.sampleRate / decimation - side.sampleRate) > 1.0)
            return "mid and side files do not match: " + sideFile.getFullPathName();
        const auto relative = std::pow (10.0f, float (double (z.getProperty ("sideGainDb", 0.0)) - gainDb) / 20.0f);
        target = makeMidSideZone (main.buffer.getReadPointer (0), main.buffer.getNumSamples(), side.buffer.getReadPointer (0),
                                  side.buffer.getNumSamples(), main.sampleRate, decimation, relative, format);
    }
    else
    {
        const int channels = main.buffer.getNumChannels();
        const float* pointers[2] = { main.buffer.getReadPointer (0), main.buffer.getReadPointer (channels > 1 ? 1 : 0) };
        target = makeZone (pointers, channels, main.buffer.getNumSamples(), main.sampleRate, format);
    }
    target.rootNote = z["root"];
    target.lowNote = z["lowNote"];
    target.highNote = z["highNote"];
    target.lowVelocity = z["lowVelocity"];
    target.highVelocity = z["highVelocity"];
    target.centsCorrection = z.getProperty ("cents", 0.0);
    target.gain = std::pow (10.0f, float (gainDb) / 20.0f);
    target.inharmonicity = std::clamp (double (z.getProperty ("inharmonicity", 0.0)), 0.0, 0.05);
    return {};
}

std::mutex cacheMutex;
std::map<std::pair<juce::String, int>, std::weak_ptr<const SampleSet>> cache;
std::set<std::pair<juce::String, int>> loadingKeys;
std::condition_variable loadFinished;
int decodedSets = 0;
}

juce::File installedDataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support")
        .getChildFile ("Ekaterina");
}

SampleLoadResult loadSampleMap (const juce::File& map, SampleFormat format, const std::function<bool()>& shouldCancel)
{
    SampleLoadResult result;
    if (! map.existsAsFile())
    {
        result.error = "sample map not found: " + map.getFullPathName();
        return result;
    }

    const auto root = juce::JSON::parse (map.loadFileAsString());
    const auto* zones = root["zones"].getArray();
    if (zones == nullptr || zones->isEmpty())
    {
        result.error = "the sample map has no zones: " + map.getFullPathName();
        return result;
    }
    for (const auto& z : *zones)
    {
        if (auto problem = validateZone (z); problem.isNotEmpty())
        {
            result.error = problem;
            return result;
        }
    }

    auto set = std::make_shared<SampleSet>();
    set->name = root["name"].toString().toStdString();
    set->zones.resize (static_cast<std::size_t> (zones->size()));
    std::vector<juce::String> errors (set->zones.size());
    std::atomic<int> next { 0 };
    std::atomic<bool> cancelled { false };

    auto work = [&]
    {
        for (int i = next++; i < zones->size() && ! cancelled.load(); i = next++)
        {
            errors[size_t (i)] = loadZone (map, zones->getReference (i), format, set->zones[size_t (i)]);
            if (errors[size_t (i)].isNotEmpty())
                cancelled = true;
        }
    };

    const int threads = juce::jlimit (1, 8, int (std::thread::hardware_concurrency()) - 1);
    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t)
        workers.emplace_back (work);
    while (next.load() < zones->size() && ! cancelled.load())
    {
        if (shouldCancel && shouldCancel())
            cancelled = true;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    for (auto& t : workers)
        t.join();

    for (const auto& e : errors)
    {
        if (e.isNotEmpty())
        {
            result.error = e;
            return result;
        }
    }
    if (cancelled.load())
    {
        result.error = "loading cancelled";
        return result;
    }

    result.samples = std::move (set);
    return result;
}

int decodedSampleSets()
{
    const std::lock_guard<std::mutex> lock (cacheMutex);
    return decodedSets;
}

SampleLoadResult acquireSharedSamples (const juce::File& map, SampleFormat format, const std::function<bool()>& shouldCancel)
{
    const auto key = std::make_pair (map.getFullPathName() + "@" + juce::String (map.loadFileAsString().hashCode64()), int (format));
    {
        std::unique_lock<std::mutex> lock (cacheMutex);
        for (;;)
        {
            if (auto existing = cache[key].lock())
                return { existing, {} };
            if (loadingKeys.insert (key).second)
                break;
            loadFinished.wait_for (lock, std::chrono::milliseconds (20));
            if (shouldCancel && shouldCancel())
                return { nullptr, "loading cancelled" };
        }
    }
    auto result = loadSampleMap (map, format, shouldCancel);
    {
        const std::lock_guard<std::mutex> lock (cacheMutex);
        ++decodedSets;
        if (result.samples != nullptr)
            cache[key] = result.samples;
        loadingKeys.erase (key);
    }
    loadFinished.notify_all();
    return result;
}

bool parsePreset (const juce::var& json, PresetData& preset, juce::String& error)
{
    if (! json.isObject())
    {
        error = "the preset is not a JSON object";
        return false;
    }
    preset.name = json["name"].toString();
    preset.samplesPath = json["samples"].toString();

    if (const auto* params = json["parameters"].getDynamicObject())
    {
        for (const auto& p : params->getProperties())
        {
            const auto id = p.name.toString();
            const ParameterDescription* match = nullptr;
            for (const auto& d : parameterDescriptions)
                if (id == d.id)
                    match = &d;
            if (match == nullptr)
            {
                error = "unknown parameter in preset: " + id;
                return false;
            }
            const auto value = float (double (p.value));
            if (! (value >= match->range.minimum && value <= match->range.maximum))
            {
                error = "parameter out of range in preset: " + id;
                return false;
            }
            preset.parameters.emplace_back (id, value);
        }
    }

    auto fields = patchFields (preset.patch);
    if (const auto* sections = json["patch"].getDynamicObject())
    {
        for (const auto& section : sections->getProperties())
        {
            const auto* values = section.value.getDynamicObject();
            if (values == nullptr)
            {
                error = "patch section is not an object: " + section.name.toString();
                return false;
            }
            for (const auto& entry : values->getProperties())
            {
                const auto key = section.name.toString() + "." + entry.name.toString();
                PatchField* field = nullptr;
                for (auto& f : fields)
                    if (key == f.key)
                        field = &f;
                if (field == nullptr)
                {
                    error = "unknown patch setting in preset: " + key;
                    return false;
                }
                const float value = entry.value.isBool() ? (bool (entry.value) ? 1.0f : 0.0f) : float (double (entry.value));
                if (! (value >= field->minimum && value <= field->maximum))
                {
                    error = "patch setting out of range in preset: " + key;
                    return false;
                }
                *field->target = value;
            }
        }
    }
    return true;
}

LoadedProgram loadPreset (const juce::File& presetFile, const juce::File& samplesFolder, SampleFormat format, const std::function<bool()>& shouldCancel)
{
    LoadedProgram loaded;
    PresetData data;
    if (! presetFile.existsAsFile())
    {
        loaded.error = "preset not found: " + presetFile.getFullPathName();
        return loaded;
    }
    if (! parsePreset (juce::JSON::parse (presetFile.loadFileAsString()), data, loaded.error))
        return loaded;

    if (data.samplesPath.isNotEmpty())
    {
        auto samples = acquireSharedSamples (samplesFolder.getChildFile (data.samplesPath), format, shouldCancel);
        if (samples.samples == nullptr)
        {
            loaded.error = samples.error;
            return loaded;
        }
        loaded.samples = samples.samples;
    }

    loaded.program = std::make_unique<Program>();
    loaded.program->name = data.name.toStdString();
    loaded.program->patch = data.patch;
    calibrateColor (loaded.program->patch);
    loaded.program->samples = loaded.samples.get();
    loaded.parameters = std::move (data.parameters);
    const auto valueOr = [&loaded] (const char* id, float fallback)
    {
        for (const auto& [name, value] : loaded.parameters)
            if (name == id)
                return value;
        return fallback;
    };
    const auto& reverb = loaded.program->patch.reverb;
    const float space = valueOr ("space", reverb.mix);
    const float length = valueOr ("spaceLength", reverb.decay);
    std::erase_if (loaded.parameters, [] (const auto& p) { return p.first == "space" || p.first == "spaceLength"; });
    loaded.parameters.emplace_back ("space", space);
    loaded.parameters.emplace_back ("spaceLength", length);
    loaded.program->baseAttack = valueOr ("attack", Parameters::attackRange.defaultValue);
    loaded.program->baseRelease = valueOr ("release", Parameters::releaseRange.defaultValue);
    return loaded;
}
}
