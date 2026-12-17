#include "Processor.h"

#include "Editor.h"

namespace
{
constexpr int eventCapacity = 4096;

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
        const auto data = ekaterina::installedDataFolder();
        const auto preset = data.getChildFile ("Presets").getChildFile (Processor::defaultPreset + ".json");
        auto loaded = ekaterina::loadPreset (preset, data.getChildFile ("Samples"), ekaterina::SampleFormat::int16,
                                             [this] { return threadShouldExit(); });
        if (threadShouldExit())
            return;
        juce::String message;
        if (loaded.program != nullptr)
            message = "Ready: " + juce::String (juce::roundToInt (double (loaded.samples != nullptr ? loaded.samples->bytes() : 0) / 1.0e6)) + " MB of samples";
        else
            message = "Error: " + loaded.error;
        owner.finishLoading (std::move (loaded), message);
    }

private:
    Processor& owner;
};

Processor::Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Ekaterina", createParameters())
{
    for (size_t i = 0; i < ekaterina::parameterDescriptions.size(); ++i)
        rawValues[i] = parameters.getRawParameterValue (ekaterina::parameterDescriptions[i].id);
    events.reserve (eventCapacity);
    keyboardState.addListener (this);
    loaderThread = std::make_unique<LoaderThread> (*this);
    loaderThread->startThread();
}

Processor::~Processor()
{
    keyboardState.removeListener (this);
    loaderThread->stopThread (5000);
}

void Processor::finishLoading (ekaterina::LoadedProgram loaded, const juce::String& message)
{
    {
        const juce::ScopedLock lock (messageLock);
        loadMessage = message;
        if (loaded.program != nullptr)
            loadedName = juce::String (loaded.program->name);
    }
    if (loaded.program == nullptr)
        return;
    program = std::move (loaded.program);
    samples = std::move (loaded.samples);
    engine.publishProgram (program.get());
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
            ->store (rawValues[i]->load (std::memory_order_relaxed), std::memory_order_relaxed);

    events.clear();
    const auto read = keyboardFifo.read (keyboardFifo.getNumReady());
    for (int i = 0; i < read.blockSize1 && events.size() < eventCapacity; ++i)
        events.push_back (keyboardEvents[size_t (read.startIndex1 + i)]);
    for (int i = 0; i < read.blockSize2 && events.size() < eventCapacity; ++i)
        events.push_back (keyboardEvents[size_t (read.startIndex2 + i)]);

    for (const auto metadata : midi)
    {
        if (events.size() >= eventCapacity)
            break;
        if (metadata.numBytes < 1 || metadata.numBytes > 3)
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
    auto current = parameters.copyState();
    current.setProperty ("schema", stateSchema, nullptr);
    current.setProperty ("preset", presetName(), nullptr);
    if (auto xml = current.createXml())
        copyXmlToBinary (*xml, destData);
}

void Processor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parameters.state.getType()))
        return;
    parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Processor();
}
