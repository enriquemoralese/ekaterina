#include "Processor.h"

#include "Editor.h"
#include "UserSounds.h"

namespace
{
constexpr int eventCapacity = 4096;
constexpr int reservedForReleases = 4096;

bool isReleaseEvent (const juce::uint8* data, int size) noexcept
{
    const int type = data[0] & 0xF0;
    if (type == 0x80)
        return true;
    if (size < 3)
        return false;
    return (type == 0x90 && data[2] == 0) || (type == 0xB0 && (data[1] == 120 || data[1] == 123 || (data[1] == 64 && data[2] < 64)));
}

bool isPlainPresetName (const juce::String& name)
{
    return name.isNotEmpty() && name == juce::File::createLegalFileName (name) && ! name.startsWithChar ('.');
}

float safeValue (const ekaterina::ParameterDescription& d, float value) noexcept
{
    return std::isfinite (value) ? std::clamp (value, d.range.minimum, d.range.maximum) : d.range.defaultValue;
}

juce::StringArray spaceNames() { return { "Cloud", "Plate", "Room", "Chapel", "Cathedral", "Garage", "Mine", "-" }; }

juce::String valueText (const ekaterina::ParameterDescription& d, float value)
{
    const juce::String id (d.id);
    if (id == "tone")
        return value >= d.range.maximum - 1.0f ? juce::String ("Open")
                                                : value >= 1000.0f ? juce::String (value / 1000.0f, 1) + " kHz"
                                                                   : juce::String (juce::roundToInt (value)) + " Hz";
    if (id == "volume")
        return juce::String (value, 1) + " dB";
    if (id == "attack")
        return value < 10.0f ? juce::String (value, 1) + " ms" : juce::String (juce::roundToInt (value)) + " ms";
    if (id == "release")
        return juce::String (value, 2) + " s";
    if (id == "dynamics")
        return juce::String (juce::roundToInt (value * 100.0f)) + " %";
    if (id == "bendRange")
        return juce::String (juce::roundToInt (value)) + " st";
    if (id == "echoTime")
        return juce::StringArray { "1/16", "1/8 T", "1/8", "1/4 T", "1/8 D", "1/4", "1/4 D", "1/2" }[juce::roundToInt (value)];
    if (id == "pumpRate")
        return juce::StringArray { "1/8", "1/4", "1/2", "1 bar" }[juce::roundToInt (value)];
    if (id == "spaceLength")
        return juce::String (value, 1) + " s";
    if (id.startsWith ("mod") && id.endsWith ("Source"))
        return value < float (ekaterina::sourceNames.size()) ? ekaterina::sourceNames[size_t (juce::roundToInt (value))] : "-";
    if (id.startsWith ("mod") && id.endsWith ("Target"))
        return value < float (ekaterina::modulationTargets.size()) ? ekaterina::modulationTargets[size_t (juce::roundToInt (value))].name : "-";
    if (id.startsWith ("mod") && id.endsWith ("Amount"))
        return (value > 0.0f ? "+" : "") + juce::String (juce::roundToInt (value * 100.0f)) + " %";
    if (id == "voiceMode")
        return value > 0.5f ? "Mono" : "Poly";
    if (id == "mpe" || id.endsWith ("Sync") || id.endsWith ("Trigger"))
        return value > 0.5f ? "On" : "Off";
    if (id == "filterMode")
        return juce::StringArray { "Off", "Low", "Band", "High" }[juce::roundToInt (value)];
    if (id == "studioSource")
        return value < float (ekaterina::studioInstruments.size()) ? ekaterina::studioInstruments[size_t (juce::roundToInt (value))].name : "-";
    if (id == "spaceType")
        return spaceNames()[juce::roundToInt (value)];
    if (id.startsWith ("layer"))
        return value <= ekaterina::layerOffDb + 0.05f ? juce::String ("Off") : (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB";
    if (id == "blendOctave")
        return (value > 0.0f ? "+" : "") + juce::String (juce::roundToInt (value)) + " oct";
    if (id.startsWith ("lfo") && id.endsWith ("Shape"))
        return juce::StringArray { "Sine", "Triangle", "Saw", "Square", "Steps", "Drift" }[juce::roundToInt (value)];
    if (id.startsWith ("lfo") && id.endsWith ("Beats"))
        return juce::StringArray { "1/16", "1/8 T", "1/8", "1/4 T", "1/4", "1/4 D", "1/2", "1 bar", "2 bars", "4 bars" }[juce::roundToInt (value)];
    if (juce::String (d.unit) == "Hz")
        return value >= 1000.0f ? juce::String (value / 1000.0f, 1) + " kHz" : juce::String (value, value < 10.0f ? 2 : 0) + " Hz";
    if (juce::String (d.unit) == "s")
        return value < 1.0f ? juce::String (juce::roundToInt (value * 1000.0f)) + " ms" : juce::String (value, 2) + " s";
    if (id == "air")
        return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB";
    return juce::String (juce::roundToInt (value * 100.0f)) + " %";
}

bool isOriginal (const juce::String& id)
{
    return juce::StringArray { "volume", "tone", "attack", "release", "dynamics", "bendRange" }.contains (id);
}

juce::NormalisableRange<float> rangeOf (const ekaterina::ParameterDescription& d)
{
    juce::NormalisableRange<float> range (d.range.minimum, d.range.maximum, d.stepped ? 1.0f : 0.0f);
    if (d.logarithmic)
        range.setSkewForCentre (std::sqrt (d.range.minimum * d.range.maximum));
    return range;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : ekaterina::parameterDescriptions)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { d.id, isOriginal (d.id) ? 1 : &d < &ekaterina::parameterDescriptions[ekaterina::namedCount] ? 2 : 3 },
            d.name,
            rangeOf (d),
            d.range.defaultValue,
            juce::AudioParameterFloatAttributes {}
                .withLabel (d.unit)
                .withStringFromValueFunction ([d] (float value, int) { return valueText (d, value); })));
    return layout;
}
}

namespace
{
juce::File favoritesFile() { return ekaterina::installedDataFolder().getChildFile ("favorites.txt"); }
}

class Processor::LoaderThread final : public juce::Thread
{
public:
    explicit LoaderThread (Processor& p) : juce::Thread ("Ekaterina loader"), owner (p) {}

    void run() override
    {
        int done = 0;
        while (! threadShouldExit())
        {
            juce::String name;
            juce::File incoming;
            int serial = 0;
            {
                const juce::ScopedLock lock (owner.messageLock);
                std::swap (incoming, owner.importRequest);
                name = owner.requestedName;
                serial = owner.requestSerial;
            }
            if (incoming != juce::File())
            {
                const auto result = usersounds::import (incoming);
                {
                    const juce::ScopedLock lock (owner.messageLock);
                    owner.importedName = result.name;
                    owner.noticeText = result.error;
                    owner.noticeTime = juce::Time::getMillisecondCounter();
                }
                owner.triggerAsyncUpdate();
            }
            if (serial != done)
            {
                done = serial;
                load (name, serial);
            }
            owner.releaseRetiredPrograms();
            juce::File impulse;
            juce::String wantedPartner;
            bool partnerChanged = false;
            {
                const juce::ScopedLock lock (owner.messageLock);
                std::swap (impulse, owner.spaceRequest);
                wantedPartner = owner.partnerRequest;
                partnerChanged = owner.partnerRequest != owner.partnerLoaded;
            }
            if (impulse != juce::File())
                acceptSpace (impulse);
            if (partnerChanged)
                owner.loadPartner (wantedPartner);
            owner.followStudio();
            owner.buildSpace (false);
            wait (120);
        }
    }

private:
    void acceptSpace (const juce::File& file)
    {
        const auto result = usersounds::importSpace (file);
        {
            const juce::ScopedLock lock (owner.messageLock);
            owner.noticeText = result.error.isEmpty() ? "Space loaded: " + result.name : result.error;
            owner.noticeTime = juce::Time::getMillisecondCounter();
            if (result.error.isNotEmpty())
                return;
            owner.spaceFile = result.name;
        }
        owner.spaceArrived = true;
        owner.triggerAsyncUpdate();
    }

    void load (const juce::String& name, int serial)
    {
        int studio = ekaterina::studioFromPreset;
        {
            const juce::ScopedLock lock (owner.messageLock);
            if (! owner.requestedApplyParameters)
                studio = owner.studioWanted();
        }
        const auto data = ekaterina::installedDataFolder();
        const auto shipped = data.getChildFile ("Presets").getChildFile (name + ".json");
        const auto mine = usersounds::folder().getChildFile (name + ".json");
        const bool isMine = ! shipped.existsAsFile() && mine.existsAsFile();
        auto loaded = ekaterina::loadPreset (isMine ? mine : shipped, isMine ? usersounds::folder() : data.getChildFile ("Samples"), ekaterina::SampleFormat::int16,
                                             [this] { return threadShouldExit(); }, data.getChildFile ("Samples"), studio);
        if (threadShouldExit())
            return;
        juce::String message;
        if (loaded.program != nullptr)
            message = "Ready: " + juce::String (juce::roundToInt (double (loaded.samples != nullptr ? loaded.samples->bytes() : 0) / 1.0e6)) + " MB of samples";
        else
            message = "Error: " + loaded.error;
        owner.finishLoading (std::move (loaded), message, name, serial);
    }

    Processor& owner;
};

Processor::Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Ekaterina", createParameters())
{
    for (size_t i = 0; i < ekaterina::parameterDescriptions.size(); ++i)
        rawValues[i] = parameters.getRawParameterValue (ekaterina::parameterDescriptions[i].id);
    events.reserve (size_t (eventCapacity + reservedForReleases));
    scanPresets();
    hostPrograms = int (std::count_if (presets.begin(), presets.end(), [] (const Preset& p) { return p.category != "Mine"; }));
    favorites.addLines (favoritesFile().loadFileAsString());
    favorites.removeEmptyStrings();
    AudioProcessor::addListener (this);
    keyboardState.addListener (this);
    loaderThread = std::make_unique<LoaderThread> (*this);
    loaderThread->startThread();
}

Processor::~Processor()
{
    cancelPendingUpdate();
    AudioProcessor::removeListener (this);
    keyboardState.removeListener (this);
    loaderThread->stopThread (5000);
}

void Processor::scanPresets()
{
    const juce::StringArray order { "Keys", "Pads", "Bells", "Mine" };
    const juce::StringArray first { "Soft Piano", "Ambient Piano", "Warm Pad", "Glass Pad" };
    std::vector<Preset> found;
    for (const auto& folder : { ekaterina::installedDataFolder().getChildFile ("Presets"), usersounds::folder() })
        for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            const auto json = juce::JSON::parse (file.loadFileAsString());
            const auto category = json["category"].toString();
            const auto name = file.getFileNameWithoutExtension();
            if (std::none_of (found.begin(), found.end(), [&name] (const Preset& p) { return p.name == name; }))
                found.push_back ({ name, order.contains (category) ? category : juce::String ("Mine"), json["description"].toString() });
        }
    const auto rank = [&] (const Preset& p) { return order.indexOf (p.category) * 100 + (first.contains (p.name) ? first.indexOf (p.name) : 50); };
    std::sort (found.begin(), found.end(), [&rank] (const Preset& a, const Preset& b)
               { return rank (a) != rank (b) ? rank (a) < rank (b) : a.name.compareNatural (b.name) < 0; });
    if (found.empty())
        found.push_back ({ defaultPreset, "Keys", {} });
    {
        const juce::ScopedLock lock (messageLock);
        presets = std::move (found);
    }
    ++listVersion;
}

const Processor::Preset* Processor::find (const juce::String& name) const
{
    for (const auto& p : presets)
        if (p.name == name)
            return &p;
    return nullptr;
}

void Processor::choosePreset (const juce::String& name)
{
    if (find (name) != nullptr && name != currentChoice())
        requestPreset (name, true);
}

void Processor::stepPreset (int direction)
{
    const int count = int (presets.size());
    const auto* active = activePreset();
    const int index = active != nullptr ? int (active - presets.data()) : 0;
    choosePreset (presets[size_t ((index + direction + count) % count)].name);
}

void Processor::importSound (const juce::File& file)
{
    {
        const juce::ScopedLock lock (messageLock);
        importRequest = file;
        noticeText = "Reading " + file.getFileName();
        noticeTime = juce::Time::getMillisecondCounter();
    }
    loaderThread->notify();
}

void Processor::shiftRoot (const juce::String& name, int semitones)
{
    const auto* preset = find (name);
    if (preset != nullptr && preset->category == "Mine" && usersounds::setRootNote (name, usersounds::rootNote (name) + semitones))
        requestPreset (name, false);
}

bool Processor::hasRoot (const juce::String& name) const { return usersounds::rootNote (name) >= 0; }

juce::String Processor::notice() const
{
    const juce::ScopedLock lock (messageLock);
    if (loadMessage.startsWith ("Error"))
        return loadMessage;
    return juce::Time::getMillisecondCounter() - noticeTime < 6000 ? noticeText : juce::String();
}

void Processor::requestPreset (const juce::String& name, bool applyParameters)
{
    {
        const juce::ScopedLock lock (messageLock);
        requestedName = name;
        requestedApplyParameters = applyParameters;
        parametersWaiting = false;
        parametersToApply.clear();
        ++requestSerial;
        loadMessage = "Loading...";
    }
    loaderThread->notify();
}

void Processor::finishLoading (ekaterina::LoadedProgram loaded, const juce::String& message, const juce::String& name, int serial)
{
    {
        const juce::ScopedLock lock (messageLock);
        if (serial != requestSerial)
            return;
        loadMessage = message;
        if (loaded.program == nullptr)
            return;
        loadedName = name;
        if (requestedApplyParameters)
        {
            parametersToApply = loaded.parameters;
            parametersWaiting = true;
            if (loaded.spaceFile.isNotEmpty())
                spaceFile = loaded.spaceFile;
            missingParameters.clear();
        }
        else if (! missingParameters.isEmpty())
        {
            parametersToApply = loaded.parameters;
        }
        retired.push_back (std::move (current));
        current.program = std::move (loaded.program);
        current.samples = std::move (loaded.samples);
        current.studio = std::move (loaded.studio);
        loadedStudio = loaded.studioSource;
        const auto& patch = current.program->patch;
        const std::array<bool, ekaterina::layerCount> present { current.samples != nullptr, patch.halo.gainDb > ekaterina::silentDb,
                                                                std::max ({ patch.glass.gainDb, patch.body.gainDb, patch.bell.gainDb }) > ekaterina::silentDb, patch.air.gainDb > ekaterina::silentDb,
                                                                patch.pad.gainDb > ekaterina::silentDb, patch.shimmer.gainDb > ekaterina::silentDb, patch.fm.gainDb > ekaterina::silentDb };
        unsigned bits = 0;
        for (size_t i = 0; i < present.size(); ++i)
            bits |= present[i] ? 1u << i : 0u;
        layers = bits;
        if (requestedApplyParameters)
            partnerRequest = find (loaded.partner) != nullptr ? loaded.partner : juce::String();
        engine.publishProgram (current.program.get());
        retiredEdge = currentEdge();
    }
    triggerAsyncUpdate();
}

uint32_t Processor::currentEdge() const noexcept
{
    std::atomic_thread_fence (std::memory_order_seq_cst);
    return blockEdges.load (std::memory_order_seq_cst);
}

bool Processor::blockHasEnded (uint32_t edge) const noexcept { return edge % 2 == 0 || currentEdge() != edge; }

void Processor::releaseRetiredPrograms()
{
    const juce::ScopedLock lock (messageLock);
    if (blockHasEnded (retiredEdge) && engine.programInUse() == current.program.get())
        retired.clear();
    if (blockHasEnded (partnerEdge) && partner.programInUse() == partnerSound.program.get())
        retiredPartners.clear();
}

int Processor::retiredPrograms() const
{
    const juce::ScopedLock lock (messageLock);
    return int (retired.size());
}

void Processor::handleAsyncUpdate()
{
    std::vector<std::pair<juce::String, float>> values;
    bool apply = false;
    juce::String added;
    juce::StringArray missing;
    {
        const juce::ScopedLock lock (messageLock);
        values.swap (parametersToApply);
        apply = parametersWaiting;
        added = std::exchange (importedName, {});
        if (! values.empty())
            missing = std::exchange (missingParameters, {});
        parametersWaiting = false;
    }
    if (added.isNotEmpty())
    {
        scanPresets();
        if (added == currentChoice())
            requestPreset (added, true);
        else
            choosePreset (added);
        return;
    }
    if (apply || ! missing.isEmpty())
    {
        for (const auto& d : ekaterina::parameterDescriptions)
        {
            if (! apply && ! missing.contains (d.id))
                continue;
            float value = d.range.defaultValue;
            for (const auto& [id, v] : values)
                if (id == d.id)
                    value = v;
            if (auto* p = parameters.getParameter (d.id))
                p->setValueNotifyingHost (p->convertTo0to1 (value));
        }
    }
    if (spaceArrived.exchange (false))
    {
        setKnob ("spaceType", float (mineSpace));
        if (knob ("space") < 0.05f)
            setKnob ("space", 0.3f);
        gestureEnded = true;
    }
    const bool restored = projectRestored.exchange (false);
    if (restored || (! apply && ! missing.isEmpty()))
    {
        history.clear();
        historyPlace = -1;
        side = 0;
        sideFilled.fill (false);
    }
    if (gestureEnded.exchange (false) || apply || restored || historyPlace < 0)
        remember();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

juce::String Processor::currentChoice() const
{
    const juce::ScopedLock lock (messageLock);
    return requestedName;
}

int Processor::getCurrentProgram()
{
    const auto choice = currentChoice();
    for (size_t i = 0; i < size_t (hostPrograms) && i < presets.size(); ++i)
        if (presets[i].name == choice)
            return int (i);
    return 0;
}

void Processor::setCurrentProgram (int index)
{
    if (index >= 0 && index < hostPrograms && index != getCurrentProgram())
        choosePreset (presets[size_t (index)].name);
}

const juce::String Processor::getProgramName (int index)
{
    return index >= 0 && index < hostPrograms ? presets[size_t (index)].name : presetName();
}

juce::String Processor::loadStatus() const
{
    const juce::ScopedLock lock (messageLock);
    return loadMessage;
}

juce::String Processor::presetName() const
{
    const juce::ScopedLock lock (messageLock);
    return loadedName;
}

void Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate;
    hostBlock = std::max (samplesPerBlock, 512);
    const auto chosen = quality();
    doubled = sampleRate < 90000.0 && (chosen == Quality::studioAlways || (chosen == Quality::studioExport && isNonRealtime()));
    const double rate = doubled ? 2.0 * sampleRate : sampleRate;
    const auto room = size_t (hostBlock) * (doubled ? 2 : 1);
    scratchRight.assign (size_t (hostBlock), 0.0f);
    for (auto* v : { &partnerLeft, &partnerRight, &wideLeft, &wideRight })
        v->assign (room, 0.0f);
    chunkEvents.reserve (size_t (eventCapacity + reservedForReleases));
    partnerEvents.reserve (size_t (eventCapacity + reservedForReleases));
    for (auto& d : decimator)
        d.reset();
    monoEvents.reserve (size_t (eventCapacity + reservedForReleases));
    mixLimiter.prepare (rate);
    engineRate = rate;
    buildSpace (true);
    engine.prepare (rate);
    partner.prepare (rate);
    setLatencySamples (doubled ? ekaterina::Decimator::latency : 0);
}

bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::stereo() || output == juce::AudioChannelSet::mono();
}

void Processor::pushKeyboardEvent (uint8_t status, uint8_t data1, uint8_t data2) noexcept
{
    const auto write = keyboardFifo.write (1);
    if (write.blockSize1 > 0)
        keyboardEvents[size_t (write.startIndex1)] = { 0, status, data1, data2 };
}

void Processor::handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity)
{
    pushKeyboardEvent (0x90, uint8_t (note), uint8_t (juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f))));
}

void Processor::handleNoteOff (juce::MidiKeyboardState*, int, int note, float)
{
    pushKeyboardEvent (0x80, uint8_t (note), 0);
}

void Processor::followTransport()
{
    auto* head = getPlayHead();
    const auto position = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
    if (! position.hasValue())
        return;
    const auto beat = position->getPpqPosition();
    for (auto* e : { &engine, &partner })
        e->setTransport (position->getBpm().orFallback (140.0), beat.orFallback (0.0), position->getIsPlaying() && beat.hasValue());
}

void Processor::trackNotes() noexcept
{
    for (const auto& e : events)
    {
        const int type = e.status & 0xF0;
        const auto note = size_t (e.data1 & 127);
        if (type == 0x90 && e.data2 > 0)
        {
            noteLevels[note].store (e.data2, std::memory_order_relaxed);
            hits[note].fetch_add (1, std::memory_order_relaxed);
        }
        else if (type == 0x80 || type == 0x90)
            noteLevels[note].store (0, std::memory_order_relaxed);
        else if (type == 0xB0 && (e.data1 == 120 || e.data1 == 123))
            for (auto& level : noteLevels)
                level.store (0, std::memory_order_relaxed);
    }
}

void Processor::renderBlock (float* left, float* right, int numSamples, std::vector<ekaterina::MidiEvent>& list)
{
    if (! doubled)
    {
        renderSounds (left, right, numSamples, list);
        return;
    }
    size_t next = 0;
    for (int done = 0; done < numSamples;)
    {
        const int chunk = std::min (numSamples - done, int (wideLeft.size()) / 2);
        chunkEvents.clear();
        while (next < list.size() && list[next].sample < done + chunk)
        {
            chunkEvents.push_back (list[next++]);
            chunkEvents.back().sample = 2 * (chunkEvents.back().sample - done);
        }
        renderSounds (wideLeft.data(), wideRight.data(), 2 * chunk, chunkEvents);
        decimator[0].process (wideLeft.data(), left + done, chunk);
        decimator[1].process (wideRight.data(), right + done, chunk);
        done += chunk;
    }
}

void Processor::renderSounds (float* left, float* right, int numSamples, const std::vector<ekaterina::MidiEvent>& list)
{
    engine.process (left, right, numSamples, list.data(), int (list.size()));
    const bool on = partnerOn.load (std::memory_order_acquire);
    if (! on && partner.programInUse() == nullptr)
    {
        partnerResting = true;
        return;
    }
    if (std::exchange (partnerResting, false))
        partner.adoptControllers (engine);

    using ekaterina::Extra;
    for (const auto id : { &ekaterina::Parameters::volume, &ekaterina::Parameters::dynamics, &ekaterina::Parameters::bendRange })
        (partner.parameters.*id).store ((engine.parameters.*id).load (std::memory_order_relaxed), std::memory_order_relaxed);
    for (const auto e : { Extra::glide, Extra::voiceMode, Extra::mpe, Extra::human })
        partner.parameters.extra[size_t (e)].store (engine.parameters.get (e), std::memory_order_relaxed);
    const float goal = on ? engine.parameters.get (Extra::blend) : 0.0f;
    const int shift = 12 * juce::roundToInt (engine.parameters.get (Extra::blendOctave));
    size_t next = 0;
    for (int done = 0; done < numSamples;)
    {
        const int chunk = std::min (numSamples - done, int (partnerLeft.size()));
        partnerEvents.clear();
        if (shift != partnerShift)
        {
            partnerEvents.push_back ({ 0, 0xB0, 123, 0 });
            partnerShift = shift;
        }
        while (next < list.size() && (list[next].sample < done + chunk || done + chunk >= numSamples))
        {
            auto e = list[next++];
            e.sample = std::max (0, e.sample - done);
            const int type = e.status & 0xF0;
            if (type == 0x80 || type == 0x90 || type == 0xA0)
            {
                const int note = e.data1 + shift;
                if (note < 0 || note > 127)
                    continue;
                e.data1 = uint8_t (note);
            }
            if (partnerEvents.size() < partnerEvents.capacity())
                partnerEvents.push_back (e);
        }
        partner.process (partnerLeft.data(), partnerRight.data(), chunk, partnerEvents.data(), int (partnerEvents.size()));
        const float step = (goal - blendGain) / float (chunk);
        for (int i = 0; i < chunk; ++i)
        {
            blendGain += step;
            left[done + i] += blendGain * partnerLeft[size_t (i)];
            right[done + i] += blendGain * partnerRight[size_t (i)];
            mixLimiter.process (left[done + i], right[done + i]);
        }
        blendGain = goal;
        done += chunk;
    }
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    blockEdges.fetch_add (1, std::memory_order_seq_cst);
    std::atomic_thread_fence (std::memory_order_seq_cst);
    const juce::ScopeGuard blockEnd { [this] { blockEdges.fetch_add (1, std::memory_order_seq_cst); } };
    const auto targets = ekaterina::parameterList (engine.parameters);
    followTransport();

    for (size_t i = 0; i < ekaterina::parameterDescriptions.size(); ++i)
        targets[i]->store (safeValue (ekaterina::parameterDescriptions[i], rawValues[i]->load (std::memory_order_relaxed)), std::memory_order_relaxed);

    events.clear();
    const auto read = keyboardFifo.read (keyboardFifo.getNumReady());
    for (int i = 0; i < read.blockSize1 && events.size() < eventCapacity; ++i)
        events.push_back (keyboardEvents[size_t (read.startIndex1 + i)]);
    for (int i = 0; i < read.blockSize2 && events.size() < eventCapacity; ++i)
        events.push_back (keyboardEvents[size_t (read.startIndex2 + i)]);

    for (const auto metadata : midi)
    {
        if (metadata.numBytes < 1 || metadata.numBytes > 3)
            continue;
        const auto limit = size_t (isReleaseEvent (metadata.data, metadata.numBytes) ? eventCapacity + reservedForReleases : eventCapacity);
        if (events.size() >= limit)
            continue;
        ekaterina::MidiEvent e;
        e.sample = juce::jlimit (0, buffer.getNumSamples() - 1, metadata.samplePosition);
        e.status = metadata.data[0];
        e.data1 = metadata.numBytes > 1 ? metadata.data[1] : 0;
        e.data2 = metadata.numBytes > 2 ? metadata.data[2] : 0;
        events.push_back (e);
    }
    trackNotes();
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() >= 2)
    {
        renderBlock (buffer.getWritePointer (0), buffer.getWritePointer (1), n, events);
        for (int c = 2; c < buffer.getNumChannels(); ++c)
            buffer.clear (c, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        auto* mono = buffer.getWritePointer (0);
        size_t next = 0;
        for (int done = 0; done < n;)
        {
            const int chunk = std::min (n - done, int (scratchRight.size()));
            monoEvents.clear();
            while (next < events.size() && events[next].sample < done + chunk)
            {
                monoEvents.push_back (events[next++]);
                monoEvents.back().sample -= done;
            }
            renderBlock (mono + done, scratchRight.data(), chunk, monoEvents);
            for (int i = 0; i < chunk; ++i)
                mono[done + i] = 0.5f * (mono[done + i] + scratchRight[size_t (i)]);
            done += chunk;
        }
    }
    midi.clear();
    pumpNow.store (engine.pumpGain(), std::memory_order_relaxed);
    if (n > 0)
        peak.store (std::max (peak.load (std::memory_order_relaxed), buffer.getMagnitude (0, n)), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* Processor::createEditor()
{
    return new Editor (*this);
}

void Processor::getStateInformation (juce::MemoryBlock& destData)
{
    auto saved = parameters.copyState();
    saved.setProperty ("schema", stateSchema, nullptr);
    saved.setProperty ("preset", currentChoice(), nullptr);
    saved.setProperty ("blend", partnerName(), nullptr);
    saved.setProperty ("spaceFile", spaceName(), nullptr);
    saved.setProperty ("quality", qualityChoice.load(), nullptr);
    if (auto xml = saved.createXml())
        copyXmlToBinary (*xml, destData);
}

void Processor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;
    auto restored = juce::ValueTree::fromXml (*xml);
    const auto preset = restored.getProperty ("preset", defaultPreset).toString();
    for (const auto& d : ekaterina::parameterDescriptions)
    {
        auto child = restored.getChildWithProperty ("id", juce::String (d.id));
        if (child.isValid() && ! std::isfinite (float (child.getProperty ("value", d.range.defaultValue))))
            child.setProperty ("value", d.range.defaultValue, nullptr);
    }
    bool needsLoading = false;
    {
        const juce::ScopedLock lock (messageLock);
        requestedApplyParameters = false;
        parametersWaiting = false;
        parametersToApply.clear();
        missingParameters.clear();
        for (const auto& d : ekaterina::parameterDescriptions)
            if (! restored.getChildWithProperty ("id", juce::String (d.id)).isValid())
                missingParameters.add (d.id);
        needsLoading = isPlainPresetName (preset) && (preset != requestedName || ! missingParameters.isEmpty());
    }
    parameters.replaceState (restored);
    setQuality (Quality (juce::jlimit (0, 2, int (restored.getProperty ("quality", 0)))));
    {
        const juce::ScopedLock lock (messageLock);
        const auto other = restored.getProperty ("blend").toString();
        const auto place = restored.getProperty ("spaceFile").toString();
        partnerRequest = isPlainPresetName (other) ? other : juce::String();
        spaceFile = isPlainPresetName (place) ? place : juce::String();
    }
    if (needsLoading)
        requestPreset (preset, false);
    projectRestored = true;
    triggerAsyncUpdate();
}

void Processor::audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int)
{
    gestureEnded = true;
    triggerAsyncUpdate();
}

void Processor::showNotice (const juce::String& text)
{
    const juce::ScopedLock lock (messageLock);
    noticeText = text;
    noticeTime = juce::Time::getMillisecondCounter();
}

void Processor::sendBend (float amount)
{
    const int value = juce::jlimit (0, 16383, 8192 + juce::roundToInt (8191.0f * amount));
    pushKeyboardEvent (0xE0, uint8_t (value & 127), uint8_t (value >> 7));
}

int Processor::studioWanted() const
{
    const auto value = [this] (ekaterina::Extra e, int offset) { return rawValues[ekaterina::indexOf (e) + size_t (offset)]->load(); };
    bool used = value (ekaterina::Extra::studio, 0) > 0.0f;
    for (int i = 0; i < ekaterina::routeCount; ++i)
        used = used || (value (ekaterina::Extra::routes, 3 * i) > 0.5f && ekaterina::modulationTargets[size_t (juce::jlimit (0, int (ekaterina::modulationTargets.size()) - 1, juce::roundToInt (value (ekaterina::Extra::routes, 3 * i + 1))))].id == std::string_view ("studio"));
    const int source = juce::roundToInt (value (ekaterina::Extra::studioSource, 0));
    return used && source < int (ekaterina::studioInstruments.size()) ? source : ekaterina::noStudio;
}

void Processor::followStudio()
{
    const juce::ScopedLock lock (messageLock);
    const int wanted = studioWanted();
    if (current.program != nullptr && ! parametersWaiting && loadedName == requestedName && wanted != ekaterina::noStudio && wanted != loadedStudio && ! loadMessage.startsWith ("Error"))
        requestPreset (juce::String (loadedName), false);
}

void Processor::loadPartner (const juce::String& name)
{
    ekaterina::LoadedProgram loaded;
    if (name.isNotEmpty())
    {
        const auto data = ekaterina::installedDataFolder();
        const auto shipped = data.getChildFile ("Presets").getChildFile (name + ".json");
        const bool isMine = ! shipped.existsAsFile();
        loaded = ekaterina::loadPreset (isMine ? usersounds::folder().getChildFile (name + ".json") : shipped, isMine ? usersounds::folder() : data.getChildFile ("Samples"),
                                        ekaterina::SampleFormat::int16, {}, data.getChildFile ("Samples"), ekaterina::studioFromPreset);
    }
    const juce::ScopedLock lock (messageLock);
    partnerLoaded = name;
    if (name != partnerRequest)
        return;
    if (loaded.program == nullptr)
    {
        partnerOn = false;
        if (name.isNotEmpty())
        {
            noticeText = "Could not load " + name;
            noticeTime = juce::Time::getMillisecondCounter();
        }
    }
    else
    {
        const auto targets = ekaterina::parameterList (partner.parameters);
        for (size_t i = 0; i < targets.size(); ++i)
        {
            const auto& d = ekaterina::parameterDescriptions[i];
            float value = d.range.defaultValue;
            for (const auto& [id, v] : loaded.parameters)
                if (id == d.id)
                    value = v;
            targets[i]->store (safeValue (d, value));
        }
        partnerSpaceFile = isPlainPresetName (loaded.spaceFile) ? loaded.spaceFile : juce::String();
        partnerOn = true;
    }
    retiredPartners.push_back (std::move (partnerSound));
    partnerSound = { std::move (loaded.program), std::move (loaded.samples), std::move (loaded.studio) };
    partner.publishProgram (partnerSound.program.get());
    partnerEdge = currentEdge();
}

void Processor::choosePartner (const juce::String& name)
{
    {
        const juce::ScopedLock lock (messageLock);
        partnerRequest = find (name) != nullptr ? name : juce::String();
    }
    loaderThread->notify();
    gestureEnded = true;
    triggerAsyncUpdate();
}

juce::String Processor::partnerName() const
{
    const juce::ScopedLock lock (messageLock);
    return partnerRequest;
}

juce::String Processor::spaceName() const
{
    const juce::ScopedLock lock (messageLock);
    return spaceFile;
}

void Processor::importSpace (const juce::File& file)
{
    {
        const juce::ScopedLock lock (messageLock);
        spaceRequest = file;
    }
    showNotice ("Reading " + file.getFileName());
    loaderThread->notify();
}

juce::File Processor::spaceSource (int type, const juce::String& mine) const
{
    if (type == mineSpace)
        return mine.isNotEmpty() ? usersounds::spacesFolder().getChildFile (mine + ".wav") : juce::File();
    if (type < 1 || type > mineSpace)
        return {};
    return ekaterina::installedDataFolder().getChildFile ("Samples").getChildFile ("spaces").getChildFile (spaceNames()[type].toLowerCase() + ".flac");
}

void Processor::updateSpace (SpaceSlot& slot, ekaterina::Engine& target, const juce::File& file, float length, bool force)
{
    if (blockHasEnded (slot.edge) && target.spaceInUse() == slot.kernel.get())
        slot.retired.clear();
    const double rate = engineRate.load();
    const auto key = file == juce::File() ? juce::String() : file.getFullPathName() + "|" + juce::String (length, 1) + "|" + juce::String (rate, 0);
    if (key == slot.key || (! force && slot.retired.size() > 3))
        return;
    auto fresh = key.isEmpty() ? nullptr : ekaterina::loadSpace (file, rate, length);
    slot.key = key;
    slot.retired.push_back (std::move (slot.kernel));
    slot.kernel = std::move (fresh);
    target.setSpace (slot.kernel.get());
    slot.edge = currentEdge();
}

void Processor::buildSpace (bool force)
{
    const juce::ScopedLock lock (spaceLock);
    const auto typeOf = [] (float value) { return juce::roundToInt (value); };
    updateSpace (mainSpace, engine, spaceSource (typeOf (rawValues[ekaterina::indexOf (ekaterina::Extra::spaceType)]->load()), spaceName()), rawValues[ekaterina::indexOf ("spaceLength")]->load(), force);
    juce::String mine;
    {
        const juce::ScopedLock names (messageLock);
        mine = partnerSpaceFile;
    }
    const auto place = partnerOn ? spaceSource (typeOf (partner.parameters.get (ekaterina::Extra::spaceType)), mine) : juce::File();
    updateSpace (partnerSpace, partner, place, ekaterina::parameterList (partner.parameters)[ekaterina::indexOf ("spaceLength")]->load(), force);
}

void Processor::setKnob (const juce::String& id, float value)
{
    if (auto* p = parameters.getParameter (id))
    {
        const float next = p->convertTo0to1 (value);
        if (next != p->getValue())
            p->setValueNotifyingHost (next);
    }
}

float Processor::knob (const juce::String& id) const { return parameters.getRawParameterValue (id)->load(); }

int Processor::routeFor (size_t target, ekaterina::Source source) const
{
    for (int i = 1; i <= ekaterina::routeCount; ++i)
    {
        const auto id = "mod" + juce::String (i);
        const int from = juce::roundToInt (knob (id + "Source"));
        if (from > 0 && size_t (juce::roundToInt (knob (id + "Target"))) == target && (source == ekaterina::Source::none || int (source) == from))
            return i;
    }
    return 0;
}

bool Processor::addRoute (ekaterina::Source source, size_t target)
{
    if (routeFor (target, source) > 0)
        return true;
    for (int i = 1; i <= ekaterina::routeCount; ++i)
    {
        const auto id = "mod" + juce::String (i);
        if (knob (id + "Source") > 0.5f && knob (id + "Target") > 0.5f)
            continue;
        setKnob (id + "Target", float (target));
        setKnob (id + "Amount", target == ekaterina::targetPitch ? 0.02f : 0.25f);
        setKnob (id + "Source", float (int (source)));
        gestureEnded = true;
        triggerAsyncUpdate();
        return true;
    }
    showNotice ("All 12 modulation slots are in use");
    return false;
}

void Processor::clearRoutes (size_t target)
{
    for (int i = 1; i <= ekaterina::routeCount; ++i)
        if (const auto id = "mod" + juce::String (i); size_t (juce::roundToInt (knob (id + "Target"))) == target)
        {
            setKnob (id + "Source", 0.0f);
            setKnob (id + "Target", 0.0f);
            setKnob (id + "Amount", 0.0f);
        }
    gestureEnded = true;
    triggerAsyncUpdate();
}

Processor::Snapshot Processor::capture() const
{
    Snapshot s;
    s.preset = currentChoice();
    s.partner = partnerName();
    s.spaceFile = spaceName();
    for (size_t i = 0; i < s.values.size(); ++i)
        s.values[i] = rawValues[i]->load();
    return s;
}

void Processor::remember()
{
    auto now = capture();
    if (historyPlace >= 0 && history[size_t (historyPlace)] == now)
        return;
    history.resize (size_t (historyPlace + 1));
    history.push_back (std::move (now));
    if (history.size() > 80)
        history.erase (history.begin());
    historyPlace = int (history.size()) - 1;
}

void Processor::apply (const Snapshot& s)
{
    if (find (s.preset) == nullptr)
    {
        showNotice (s.preset + " is no longer there");
        return;
    }
    for (size_t i = 0; i < s.values.size(); ++i)
        setKnob (ekaterina::parameterDescriptions[i].id, s.values[i]);
    {
        const juce::ScopedLock lock (messageLock);
        partnerRequest = s.partner;
        spaceFile = s.spaceFile;
    }
    if (s.preset != currentChoice())
        requestPreset (s.preset, false);
    loaderThread->notify();
}

void Processor::undo()
{
    if (canUndo())
        apply (history[size_t (--historyPlace)]);
}

void Processor::redo()
{
    if (canRedo())
        apply (history[size_t (++historyPlace)]);
}

void Processor::swapSides()
{
    sides[size_t (side)] = capture();
    sideFilled[size_t (side)] = true;
    side = 1 - side;
    if (! sideFilled[size_t (side)])
        return;
    apply (sides[size_t (side)]);
    remember();
}

void Processor::setQuality (Quality q)
{
    if (qualityChoice.exchange (int (q)) == int (q) || hostRate <= 0.0)
        return;
    suspendProcessing (true);
    {
        const juce::ScopedLock lock (getCallbackLock());
        prepareToPlay (hostRate, hostBlock);
    }
    suspendProcessing (false);
}

void Processor::toggleFavorite (const juce::String& name)
{
    const bool wanted = ! favorites.contains (name);
    favorites = juce::StringArray::fromLines (favoritesFile().loadFileAsString());
    favorites.removeEmptyStrings();
    favorites.removeString (name);
    if (wanted)
        favorites.add (name);
    favoritesFile().replaceWithText (favorites.joinIntoString ("\n"));
    ++listVersion;
}

juce::String Processor::saveSound (const juce::String& wantedName)
{
    const auto from = currentChoice();
    const auto shipped = ekaterina::installedDataFolder().getChildFile ("Presets").getChildFile (from + ".json");
    const bool isMine = ! shipped.existsAsFile();
    auto json = juce::JSON::parse ((isMine ? usersounds::folder().getChildFile (from + ".json") : shipped).loadFileAsString());
    auto* object = json.getDynamicObject();
    if (object == nullptr || ! usersounds::folder().createDirectory())
    {
        showNotice ("Could not save the sound");
        return {};
    }
    const auto name = isMine && wantedName == from ? from : usersounds::availableName (wantedName);
    remember();
    if (const auto recording = usersounds::folder().getChildFile (object->getProperty ("samples").toString()).getParentDirectory();
        isMine && name != from && object->getProperty ("samples").toString().isNotEmpty() && recording.isAChildOf (usersounds::folder()))
    {
        if (! recording.copyDirectoryTo (usersounds::folder().getChildFile (name)))
        {
            showNotice ("Could not save the sound");
            return {};
        }
        object->setProperty ("samples", name + "/map.json");
    }
    for (const auto& [key, id, range] : { std::tuple { "baseAttack", "attack", ekaterina::Parameters::attackRange }, std::tuple { "baseRelease", "release", ekaterina::Parameters::releaseRange } })
        if (! object->hasProperty (key))
        {
            const auto base = json["parameters"][id];
            object->setProperty (key, base.isVoid() ? juce::var (range.defaultValue) : base);
        }
    auto values = std::make_unique<juce::DynamicObject>();
    for (size_t i = 0; i < ekaterina::parameterDescriptions.size(); ++i)
        values->setProperty (ekaterina::parameterDescriptions[i].id, double (safeValue (ekaterina::parameterDescriptions[i], rawValues[i]->load())));
    object->setProperty ("name", name);
    object->setProperty ("category", "Mine");
    object->setProperty ("description", "Made from " + from);
    object->setProperty ("parameters", juce::var (values.release()));
    object->setProperty ("blend", partnerName());
    object->setProperty ("spaceFile", spaceName());
    if (const auto samples = object->getProperty ("samples").toString(); samples.isNotEmpty() && ! isMine)
        object->setProperty ("samples", "../Samples/" + samples);
    if (! usersounds::folder().getChildFile (name + ".json").replaceWithText (juce::JSON::toString (json)))
    {
        showNotice ("Could not save the sound");
        return {};
    }
    showNotice ("Saved in Mine: " + name);
    scanPresets();
    requestPreset (name, false);
    remember();
    return name;
}

bool Processor::deleteSound (const juce::String& name)
{
    const auto* preset = find (name);
    if (preset == nullptr || preset->category != "Mine" || ! usersounds::folder().getChildFile (name + ".json").moveToTrash())
        return false;
    showNotice ("Moved to the Trash: " + name);
    forgetSound (name);
    return true;
}

void Processor::forgetSound (const juce::String& name)
{
    scanPresets();
    const auto isGone = [&name] (const Snapshot& s) { return s.preset == name; };
    const auto place = history.begin() + std::min (historyPlace + 1, int (history.size()));
    historyPlace -= int (std::count_if (history.begin(), place, isGone));
    std::erase_if (history, isGone);
    for (auto& s : history)
        if (s.partner == name)
            s.partner.clear();
    for (size_t i = 0; i < sides.size(); ++i)
    {
        sideFilled[i] = sideFilled[i] && ! isGone (sides[i]);
        if (sides[i].partner == name)
            sides[i].partner.clear();
    }
    if (name == partnerName())
        choosePartner ({});
    if (name == currentChoice())
        requestPreset (defaultPreset, true);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Processor();
}
