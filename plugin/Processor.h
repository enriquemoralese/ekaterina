#pragma once

#include "Engine.h"
#include "loading/SampleLoader.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>
#include <vector>

class Processor final : public juce::AudioProcessor,
                        private juce::MidiKeyboardState::Listener,
                        private juce::AsyncUpdater
{
public:
    static constexpr int stateSchema = 2;

    Processor();
    ~Processor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override { return std::max (1, presetNames.size()); }
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& state() noexcept { return parameters; }
    juce::MidiKeyboardState& keyboard() noexcept { return keyboardState; }
    juce::String loadStatus() const;
    juce::String presetName() const;
    int retiredPrograms() const;

    static inline const juce::String defaultPreset { "Soft Piano" };

private:
    class LoaderThread;

    void handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void pushKeyboardEvent (uint8_t status, uint8_t data1, uint8_t data2) noexcept;
    void finishLoading (ekaterina::LoadedProgram loaded, const juce::String& message, const juce::String& name, int serial);
    juce::String currentChoice() const;
    void requestPreset (const juce::String& name, bool applyParameters);
    void releaseRetiredPrograms();
    void handleAsyncUpdate() override;

    juce::AudioProcessorValueTreeState parameters;
    std::array<std::atomic<float>*, ekaterina::parameterDescriptions.size()> rawValues {};
    ekaterina::Engine engine;
    juce::MidiKeyboardState keyboardState;

    static constexpr int keyboardCapacity = 256;
    juce::AbstractFifo keyboardFifo { keyboardCapacity };
    std::array<ekaterina::MidiEvent, keyboardCapacity> keyboardEvents {};

    std::vector<ekaterina::MidiEvent> events;
    std::vector<float> scratchRight = std::vector<float> (512, 0.0f);
    struct LoadedSound
    {
        std::unique_ptr<ekaterina::Program> program;
        std::shared_ptr<const ekaterina::SampleSet> samples;
    };

    juce::StringArray presetNames;
    LoadedSound current;
    std::vector<LoadedSound> retired;
    std::unique_ptr<LoaderThread> loaderThread;
    mutable juce::CriticalSection messageLock;
    juce::String loadMessage { "Loading..." };
    juce::String loadedName { defaultPreset };
    juce::String requestedName { defaultPreset };
    bool requestedApplyParameters = false;
    int requestSerial = 1;
    bool parametersWaiting = false;
    std::vector<std::pair<juce::String, float>> parametersToApply;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
