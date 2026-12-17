#include "Processor.h"

#include "Editor.h"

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
    return juce::String (juce::roundToInt (value)) + " st";
}

juce::NormalisableRange<float> rangeOf (const ekaterina::ParameterDescription& d)
{
    juce::NormalisableRange<float> range (d.range.minimum, d.range.maximum, juce::String (d.id) == "bendRange" ? 1.0f : 0.0f);
    if (d.logarithmic)
        range.setSkewForCentre (std::sqrt (d.range.minimum * d.range.maximum));
    return range;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : ekaterina::parameterDescriptions)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { d.id, 1 },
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
            int serial = 0;
            {
                const juce::ScopedLock lock (owner.messageLock);
                name = owner.requestedName;
                serial = owner.requestSerial;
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
        const auto preset = data.getChildFile ("Presets").getChildFile (name + ".json");
        auto loaded = ekaterina::loadPreset (preset, data.getChildFile ("Samples"), ekaterina::SampleFormat::int16,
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
    for (const auto& file : ekaterina::installedDataFolder().getChildFile ("Presets").findChildFiles (juce::File::findFiles, false, "*.json"))
        presetNames.add (file.getFileNameWithoutExtension());
    presetNames.sortNatural();
    if (! presetNames.contains (defaultPreset))
        presetNames.insert (0, defaultPreset);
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
    {
        const juce::ScopedLock lock (messageLock);
        values.swap (parametersToApply);
        apply = parametersWaiting;
        parametersWaiting = false;
    }
    if (apply)
    {
        for (const auto& d : ekaterina::parameterDescriptions)
        {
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
    const auto index = presetNames.indexOf (currentChoice());
    return std::max (0, index);
}

void Processor::setCurrentProgram (int index)
{
    if (index < 0 || index >= presetNames.size() || presetNames[index] == currentChoice())
        return;
    requestPreset (presetNames[index], true);
}

const juce::String Processor::getProgramName (int index)
{
    return index >= 0 && index < presetNames.size() ? presetNames[index] : presetName();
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

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    for (size_t i = 0; i < ekaterina::parameterDescriptions.size(); ++i)
        ekaterina::parameterById (engine.parameters, ekaterina::parameterDescriptions[i].id)
            ->store (safeValue (ekaterina::parameterDescriptions[i], rawValues[i]->load (std::memory_order_relaxed)), std::memory_order_relaxed);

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
        needsLoading = isPlainPresetName (preset) && preset != requestedName;
    }
    parameters.replaceState (restored);
    if (needsLoading)
        requestPreset (preset, false);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Processor();
}
