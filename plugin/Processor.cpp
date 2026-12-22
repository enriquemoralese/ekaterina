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
            juce::ParameterID { d.id, isOriginal (d.id) ? 1 : 2 },
            d.name,
            rangeOf (d),
            d.range.defaultValue,
            juce::AudioParameterFloatAttributes {}
                .withLabel (d.unit)
                .withStringFromValueFunction ([d] (float value, int) { return valueText (d, value); })));
    return layout;
}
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
            wait (250);
        }
    }

private:
    void load (const juce::String& name, int serial)
    {
        const auto data = ekaterina::installedDataFolder();
        const auto shipped = data.getChildFile ("Presets").getChildFile (name + ".json");
        const auto mine = usersounds::folder().getChildFile (name + ".json");
        const bool isMine = ! shipped.existsAsFile() && mine.existsAsFile();
        auto loaded = ekaterina::loadPreset (isMine ? mine : shipped, isMine ? usersounds::folder() : data.getChildFile ("Samples"), ekaterina::SampleFormat::int16,
                                             [this] { return threadShouldExit(); });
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
    keyboardState.addListener (this);
    loaderThread = std::make_unique<LoaderThread> (*this);
    loaderThread->startThread();
}

Processor::~Processor()
{
    cancelPendingUpdate();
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
    presets = std::move (found);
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
            missingParameters.clear();
        }
        else if (! missingParameters.isEmpty())
        {
            parametersToApply = loaded.parameters;
        }
        retired.push_back (std::move (current));
        current.program = std::move (loaded.program);
        current.samples = std::move (loaded.samples);
        engine.publishProgram (current.program.get());
    }
    triggerAsyncUpdate();
}

void Processor::releaseRetiredPrograms()
{
    const juce::ScopedLock lock (messageLock);
    if (engine.programInUse() == current.program.get())
        retired.clear();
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
    scratchRight.assign (size_t (std::max (samplesPerBlock, 512)), 0.0f);
    engine.prepare (sampleRate);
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
    engine.setTransport (position->getBpm().orFallback (140.0), beat.orFallback (0.0), position->getIsPlaying() && beat.hasValue());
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

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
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
        engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), n, events.data(), int (events.size()));
        for (int c = 2; c < buffer.getNumChannels(); ++c)
            buffer.clear (c, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        auto* mono = buffer.getWritePointer (0);
        int done = 0;
        size_t firstEvent = 0;
        while (done < n)
        {
            const int chunk = std::min (n - done, int (scratchRight.size()));
            size_t lastEvent = firstEvent;
            while (lastEvent < events.size() && events[lastEvent].sample < done + chunk)
                events[lastEvent++].sample -= done;
            engine.process (mono + done, scratchRight.data(), chunk, events.data() + firstEvent, int (lastEvent - firstEvent));
            for (int i = 0; i < chunk; ++i)
                mono[done + i] = 0.5f * (mono[done + i] + scratchRight[size_t (i)]);
            firstEvent = lastEvent;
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
    if (needsLoading)
        requestPreset (preset, false);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Processor();
}
