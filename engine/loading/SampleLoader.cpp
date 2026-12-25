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
    target.take = int (z.getProperty ("take", -1));
    target.loopStart = juce::int64 (z.getProperty ("loopStart", 0));
    target.loopEnd = juce::int64 (z.getProperty ("loopEnd", 0));
    if (target.loopEnd != 0 && (target.loopStart < 0 || target.loopEnd <= target.loopStart || target.loopEnd >= target.length() - 1))
        return "zone with a loop outside the sound: " + z["file"].toString();
    target.louderLagSeconds = std::clamp (double (z.getProperty ("louderLagMs", 0.0)), -20.0, 20.0) / 1000.0;
    target.waitSeconds = std::clamp (double (z.getProperty ("waitMs", 0.0)), 0.0, 20.0) / 1000.0;
    target.inharmonicity = std::clamp (double (z.getProperty ("inharmonicity", 0.0)), 0.0, 0.05);
    return {};
}

constexpr double spaceLevel = 0.4;

/** Time to fall 60 dB, read from the energy still to come between -5 and -30 dB. */
double decaySeconds (const juce::AudioBuffer<float>& impulse, double sampleRate)
{
    const int length = impulse.getNumSamples();
    std::vector<double> remaining (size_t (length + 1), 0.0);
    for (int i = length - 1; i >= 0; --i)
    {
        const double l = impulse.getSample (0, i);
        const double r = impulse.getSample (1, i);
        remaining[size_t (i)] = remaining[size_t (i + 1)] + l * l + r * r;
    }
    const auto below = [&] (double db)
    {
        const double limit = remaining[0] * std::pow (10.0, db / 10.0);
        return double (std::lower_bound (remaining.begin(), remaining.end(), limit, std::greater<>()) - remaining.begin()) / sampleRate;
    };
    return std::clamp (2.4 * (below (-30.0) - below (-5.0)), 0.1, 20.0);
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
    set->attack = std::clamp (double (root.getProperty ("attack", 0.0)), 0.0, 10.0);
    set->release = std::clamp (double (root.getProperty ("release", 0.0)), 0.0, 20.0);
    set->spread = std::clamp (float (double (root.getProperty ("spread", 0.0))), 0.0f, 1.0f);
    set->gain = std::pow (10.0f, std::clamp (float (double (root.getProperty ("levelDb", 0.0))), -40.0f, 40.0f) / 20.0f);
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

juce::var drawingToVar (const Drawing& drawing)
{
    if (drawing.isEmpty())
        return {};
    juce::Array<juce::var> points;
    for (const auto& p : drawing.points)
        points.add (juce::Array<juce::var> { double (p.x), double (p.y), double (p.bend) });
    auto* object = new juce::DynamicObject();
    const juce::var made (object);
    object->setProperty ("base", drawing.base);
    object->setProperty ("points", points);
    return made;
}

bool drawingFromVar (const juce::var& json, Drawing& drawing)
{
    drawing = {};
    if (json.isVoid())
        return true;
    const auto* points = json["points"].getArray();
    if (points == nullptr || points->size() > Drawing::largest)
        return false;
    Drawing read;
    read.base = int (json["base"]);
    for (const auto& p : *points)
    {
        if (p.size() != 3)
            return false;
        read.points.push_back ({ float (double (p[0])), float (double (p[1])), float (double (p[2])) });
    }
    if (! read.isValid())
        return false;
    drawing = std::move (read);
    return true;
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
    preset.partner = json["blend"].toString();
    preset.spaceFile = json["spaceFile"].toString();
    for (size_t i = 0; i < preset.waves.size(); ++i)
        if (const auto key = "lfo" + juce::String (int (i) + 1) + "Wave"; ! drawingFromVar (json[juce::Identifier (key)], preset.waves[i]))
        {
            error = "damaged wave in preset: " + key;
            return false;
        }
    const auto base = [&json] (const char* key, const ParameterRange& range)
    {
        const double value = json[key];
        return json[key].isVoid() || ! std::isfinite (value) ? -1.0f : juce::jlimit (range.minimum, range.maximum, float (value));
    };
    preset.baseAttack = base ("baseAttack", Parameters::attackRange);
    preset.baseRelease = base ("baseRelease", Parameters::releaseRange);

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

LoadedProgram loadPreset (const juce::File& presetFile, const juce::File& samplesFolder, SampleFormat format, const std::function<bool()>& shouldCancel,
                          const juce::File& studioFolder, int studioSource)
{
    if (presetFile.existsAsFile())
        return loadRecipe (presetFile.loadFileAsString(), samplesFolder, format, shouldCancel, studioFolder, studioSource);
    LoadedProgram missing;
    missing.error = "preset not found: " + presetFile.getFullPathName();
    return missing;
}

LoadedProgram loadRecipe (const juce::String& recipe, const juce::File& samplesFolder, SampleFormat format, const std::function<bool()>& shouldCancel,
                          const juce::File& studioFolder, int studioSource)
{
    LoadedProgram loaded;
    PresetData data;
    const auto json = juce::JSON::parse (recipe);
    if (! parsePreset (json, data, loaded.error))
        return loaded;
    loaded.recipe = juce::JSON::toString (json, true);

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
    loaded.partner = data.partner;
    loaded.spaceFile = data.spaceFile;
    loaded.waves = data.waves;
    loaded.parameters = std::move (data.parameters);
    const auto valueOr = [&loaded] (const char* id, float fallback)
    {
        for (const auto& [name, value] : loaded.parameters)
            if (name == id)
                return value;
        return fallback;
    };
    const int source = studioSource == studioFromPreset && valueOr ("studio", 0.0f) > 0.0f ? int (std::lround (valueOr ("studioSource", 0.0f))) : studioSource;
    if (source >= 0 && source < int (studioInstruments.size()))
    {
        auto model = acquireSharedSamples (studioFolder.getChildFile (studioInstruments[size_t (source)].folder).getChildFile ("map.json"), format, shouldCancel);
        if (model.samples == nullptr)
        {
            loaded.program.reset();
            loaded.error = model.error;
            return loaded;
        }
        loaded.studio = model.samples;
        loaded.program->studio = loaded.studio.get();
        loaded.program->studioGain = std::pow (10.0f, -loaded.program->patch.master.gainDb / 20.0f);
        loaded.studioSource = source;
    }
    const auto& reverb = loaded.program->patch.reverb;
    const float space = valueOr ("space", reverb.mix);
    const float length = valueOr ("spaceLength", reverb.decay);
    std::erase_if (loaded.parameters, [] (const auto& p) { return p.first == "space" || p.first == "spaceLength"; });
    loaded.parameters.emplace_back ("space", space);
    loaded.parameters.emplace_back ("spaceLength", length);
    loaded.program->baseAttack = data.baseAttack >= 0.0f ? data.baseAttack : valueOr ("attack", Parameters::attackRange.defaultValue);
    loaded.program->baseRelease = data.baseRelease >= 0.0f ? data.baseRelease : valueOr ("release", Parameters::releaseRange.defaultValue);
    return loaded;
}

juce::String shippedSpaceFile (int type, int place)
{
    if (place > 0)
        return place <= int (authorSpaces.size()) ? juce::String (authorSpaces[size_t (place - 1)].name).toLowerCase() + ".flac" : juce::String();
    return type > 0 && type <= int (shippedSpaces.size()) ? juce::String (shippedSpaces[size_t (type - 1)]).toLowerCase() + ".flac" : juce::String();
}

std::unique_ptr<SpaceKernel> loadSpace (const juce::File& file, double sampleRate, double seconds, bool isPlace)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 32 || reader->sampleRate < 8000.0 || reader->numChannels < 1)
        return nullptr;
    const int length = int (std::min<juce::int64> (reader->lengthInSamples, juce::int64 (12.0 * reader->sampleRate)));
    juce::AudioBuffer<float> source (2, length);
    if (! reader->read (&source, 0, length, 0, true, true))
        return nullptr;

    const double ratio = reader->sampleRate / sampleRate;
    const int whole = int (length / ratio);
    const int wanted = isPlace ? std::min (whole, SpaceKernel::longest) : whole;
    const double fade = (wanted < whole ? 1.0 : 0.05) * sampleRate;
    juce::AudioBuffer<float> impulse (2, wanted);
    impulse.clear();
    if (std::abs (ratio - 1.0) < 1.0e-9)
        for (int c = 0; c < 2; ++c)
            impulse.copyFrom (c, 0, source, c, 0, wanted);
    else
    {
        const double band = std::min (1.0, 1.0 / ratio) * 0.95;
        constexpr int reach = 24;
        for (int c = 0; c < 2; ++c)
        {
            const auto* in = source.getReadPointer (c);
            auto* out = impulse.getWritePointer (c);
            for (int i = 0; i < wanted; ++i)
            {
                const double at = i * ratio;
                const int centre = int (at);
                double sum = 0.0;
                for (int k = std::max (0, centre - reach + 1); k <= std::min (length - 1, centre + reach); ++k)
                {
                    const double x = at - k;
                    const double window = 0.5 + 0.5 * std::cos (M_PI * x / (reach + 1.0));
                    sum += in[k] * window * (std::abs (x) < 1.0e-9 ? band : std::sin (M_PI * band * x) / (M_PI * x));
                }
                out[i] = float (sum);
            }
        }
    }

    const double natural = decaySeconds (impulse, sampleRate);
    const double rate = seconds > 0.0 ? std::log (1000.0) * (1.0 / natural - 1.0 / std::clamp (seconds, 0.2, 2.0 * natural)) : 0.0;
    double energy = 0.0;
    for (int c = 0; c < 2; ++c)
    {
        auto* x = impulse.getWritePointer (c);
        for (int i = 0; i < wanted; ++i)
        {
            const double closing = std::min (1.0, double (wanted - i) / fade);
            x[i] *= float (std::exp (rate * i / sampleRate) * closing);
            energy += double (x[i]) * double (x[i]);
        }
    }
    if (! (energy > 1.0e-12) || ! std::isfinite (energy))
        return nullptr;
    const double perSample = isPlace ? 48000.0 / sampleRate : 1.0;
    impulse.applyGain (float (spaceLevel * std::sqrt (perSample / (0.5 * energy))));
    return std::make_unique<SpaceKernel> (impulse.getReadPointer (0), impulse.getReadPointer (1), isPlace ? wanted : std::min (wanted, SpaceKernel::firstLongest));
}
}
