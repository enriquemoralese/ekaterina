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
    static constexpr int stateSchema = 3;

    struct Preset
    {
        juce::String name;
        juce::String category;
        juce::String description;
    };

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

    int getNumPrograms() override { return std::max (1, hostPrograms); }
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

    const std::vector<Preset>& presetList() const noexcept { return presets; }
    int presetListVersion() const noexcept { return listVersion; }
    const Preset* activePreset() const { return find (currentChoice()); }
    void choosePreset (const juce::String& name);
    void stepPreset (int direction);
    void importSound (const juce::File& file);
    void shiftRoot (const juce::String& name, int semitones);
    juce::String notice() const;
    float noteLevel (int note) const noexcept { return float (noteLevels[size_t (note & 127)].load (std::memory_order_relaxed)) / 127.0f; }
    int noteHits (int note) const noexcept { return int (hits[size_t (note & 127)].load (std::memory_order_relaxed)); }
    float outputPeak() noexcept { return peak.exchange (0.0f); }
    float pumpGain() const noexcept { return pumpNow.load (std::memory_order_relaxed); }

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
    void scanPresets();
    void followTransport();
    void trackNotes() noexcept;
    const Preset* find (const juce::String& name) const;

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

    std::vector<Preset> presets;
    int listVersion = 0;
    int hostPrograms = 0;
    juce::File importRequest;
    juce::String importedName;
    juce::String noticeText;
    juce::uint32 noticeTime = 0;
    std::array<std::atomic<uint8_t>, 128> noteLevels {};
    std::array<std::atomic<uint32_t>, 128> hits {};
    std::atomic<float> peak { 0.0f };
    std::atomic<float> pumpNow { 1.0f };
    juce::StringArray missingParameters;
    LoadedSound current;
    std::vector<LoadedSound> retired;
    std::unique_ptr<LoaderThread> loaderThread;
    mutable juce::CriticalSection messageLock;
    juce::String loadMessage { "Loading..." };
    juce::String loadedName { defaultPreset };
    juce::String requestedName { defaultPreset };
    bool requestedApplyParameters = true;
    int requestSerial = 1;
    bool parametersWaiting = false;
    std::vector<std::pair<juce::String, float>> parametersToApply;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
