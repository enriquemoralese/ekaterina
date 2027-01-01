#pragma once

#include "Blend.h"
#include "Decimator.h"
#include "Engine.h"
#include "Scope.h"
#include "Vocal.h"
#include "loading/SampleLoader.h"
#include "loading/VocalLoader.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class Processor final : public juce::AudioProcessor,
                        private juce::MidiKeyboardState::Listener,
                        private juce::AsyncUpdater,
                        private juce::AudioProcessorListener
{
public:
    static constexpr int stateSchema = 7;
    static constexpr int mineSpace = 6;

    struct Preset
    {
        juce::String name;
        juce::String category;
        juce::String description;
        bool pair = false;
    };

    struct Snapshot
    {
        juce::String preset;
        juce::String partner;
        juce::String spaceFile;
        juce::String voice;
        std::array<ekaterina::Drawing, 2> waves;
        std::array<float, ekaterina::parameterDescriptions.size()> values {};
        std::array<float, ekaterina::vocalCount> vocal {};
        std::array<ekaterina::MoveLane, ekaterina::moveKinds> moves;
        std::array<float, ekaterina::moveDescriptions.size()> moveValues {};
        std::optional<std::pair<float, float>> sung;
        juce::String recipe;
        juce::String partnerRecipe;
        /** The recipes follow the names and arrive with the load, and `sung` follows the voice, so they are not a change of their own. */
        bool operator== (const Snapshot& o) const
        {
            return preset == o.preset && partner == o.partner && spaceFile == o.spaceFile && voice == o.voice && waves == o.waves && values == o.values && vocal == o.vocal && moves == o.moves && moveValues == o.moveValues;
        }
    };

    enum class Quality { normal, studioExport, studioAlways };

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

    /** The families of the instrument's own sounds, in the order the browser shows them. */
    static juce::StringArray families();

    /** A sound that already plays two is not offered as the second one of a blend: only its first half would be heard. */
    static bool canBeSecond (const Preset& preset);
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
    bool hasLayer (size_t layer) const noexcept { return (layers.load() >> layer & 1u) != 0; }
    bool hasRoot (const juce::String& name) const;
    void showNotice (const juce::String& text);

    void choosePartner (const juce::String& name);
    juce::String partnerName() const;
    void importSpace (const juce::File& file);
    /** An author reverb counted from 1, with the length it was made with. Zero goes back to Reverb Type. */
    void choosePlace (int place);
    juce::String spaceName() const;
    juce::String saveSound (const juce::String& wantedName);
    bool deleteSound (const juce::String& name);
    void forgetSound (const juce::String& name);
    bool isFavorite (const juce::String& name) const { return favorites.contains (name); }
    void toggleFavorite (const juce::String& name);

    bool canUndo() const noexcept { return historyPlace > 0; }
    bool canRedo() const noexcept { return historyPlace + 1 < int (history.size()); }
    void undo();
    void redo();
    void swapSides();
    int activeSide() const noexcept { return side; }

    const std::vector<ekaterina::VocalInfo>& voiceList() const noexcept { return voices; }
    int voiceListVersion() const noexcept { return voicesVersion; }
    juce::String voiceName() const;
    std::shared_ptr<const ekaterina::VocalKit> voiceKit() const;
    juce::String voiceTrouble() const;
    void openVoices();
    void chooseVoice (const juce::String& name);

    /** Plays a singer the way the last one was played, once the voice chosen no longer speaks. */
    void leaveSpeech();
    void importVoice (const juce::File& file);
    bool deleteVoice (const juce::String& name);
    void cutVoice (const juce::String& name, bool byPhrase);
    bool voiceIsCutByPhrase (const juce::String& name) const;
    void playSlice (int slice);
    void leaveSamplesOnly();
    int samplesMode() const noexcept { return juce::roundToInt (vocalValues[size_t (ekaterina::Vocal::on)]->load()); }
    int slicePlaying() const noexcept { return vocal.shownSlice(); }
    float slicePlace() const noexcept { return vocal.shownPlace(); }
    float chopStep() const noexcept { return vocal.shownStep(); }
    double tempo() const noexcept { return hostTempo.load(); }
    /** Two bars of the current chop with its effects, as a WAV that loops. */
    juce::File bounceChop (juce::String& error);
    /** One cut from beginning to end, with the effects and their tail. */
    juce::File bouncePhrase (int slice, juce::String& error);

    void setQuality (Quality q);
    Quality quality() const noexcept { return Quality (qualityChoice.load()); }

    void setKnob (const juce::String& id, float value);
    float knob (const juce::String& id) const;
    /** The drawing of an LFO, empty when it plays its fixed shape. */
    ekaterina::Drawing wave (int lfo) const;
    void setWave (int lfo, const ekaterina::Drawing& drawing);
    /** Closes an edit made with the mouse, so undo returns to before it. */
    void finishWave();
    /** What an effect does along the song. It belongs to the song, so choosing another sound keeps it. */
    ekaterina::MoveLane moveLane (ekaterina::MoveKind kind) const;
    void setMoveLane (ekaterina::MoveKind kind, const ekaterina::MoveLane& lane);
    /** Where the song is, in bars from 0, or less than 0 while it is stopped. */
    double songBar() const noexcept { return shownBar.load (std::memory_order_relaxed); }
    double shownCycles (int lfo) const noexcept { return engine.shownCycles (lfo); }
    uint32_t shownSeed (int lfo) const noexcept { return engine.shownSeed (lfo); }
    int routeFor (size_t target, ekaterina::Source source = ekaterina::Source::none) const;
    bool addRoute (ekaterina::Source source, size_t target);
    void clearRoutes (size_t target, ekaterina::Source source = ekaterina::Source::none);
    /** What moves a knob, short enough for its label: the newest source and how many more. Sources with no amount do not count. */
    juce::String movedBy (size_t target) const;
    void sendWheel (float amount) { pushKeyboardEvent (0xB0, 1, uint8_t (juce::jlimit (0, 127, juce::roundToInt (127.0f * amount)))); }
    void sendBend (float amount);
    float shownOffset (size_t parameter) const noexcept { return engine.shownOffset (parameter); }
    float shownSource (ekaterina::Source source) const noexcept { return engine.shownSource (size_t (source)); }
    float noteLevel (int note) const noexcept { return float (noteLevels[size_t (note & 127)].load (std::memory_order_relaxed)) / 127.0f; }
    int noteHits (int note) const noexcept { return int (hits[size_t (note & 127)].load (std::memory_order_relaxed)); }
    /** What leaves the plugin, for drawing it. */
    Scope& scope() noexcept { return heard; }
    /** The rate the engine works at, twice the song's in HQ. */
    double soundRate() const noexcept { return engineRate; }
    double songRate() const noexcept { return hostRate; }
    float outputPeak() noexcept { return peak.exchange (0.0f); }
    float pumpGain() const noexcept { return pumpNow.load (std::memory_order_relaxed); }

    static inline const juce::String defaultPreset { "Soft Piano" };
    static inline const juce::String defaultVoice { "Ruby" };

private:
    class LoaderThread;

    void handleNoteOn (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void pushKeyboardEvent (uint8_t status, uint8_t data1, uint8_t data2) noexcept;
    void finishLoading (ekaterina::LoadedProgram loaded, const juce::String& message, const juce::String& name, int serial);
    juce::String currentChoice() const;
    void requestPreset (const juce::String& name, bool applyParameters, const juce::String& withRecipe = {});
    void requestPartner (const juce::String& name, const juce::String& withRecipe = {});
    /** Goes back to a blend of a project or of the history, and leaves it alone when it is the one in use. */
    void returnToPartner (const juce::String& name, const juce::String& withRecipe);
    juce::String currentRecipe() const;
    struct ExportInputs
    {
        int serial = 0;
        int studio = 0;
        int voiceSerial = 0;
        int partnerSerial = 0;
        std::array<int, 5> spaces {};
        juce::String voice, space;
        bool operator== (const ExportInputs&) const = default;
    };
    ExportInputs exportInputs() const;
    void waitForSound();
    void releaseRetiredPrograms();
    void handleAsyncUpdate() override;
    void scanPresets();
    uint32_t currentEdge() const noexcept;
    bool blockHasEnded (uint32_t edge) const noexcept;
    void followTransport();
    void trackNotes() noexcept;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override;
    void renderBlock (float* left, float* right, int numSamples, std::vector<ekaterina::MidiEvent>& list);
    void renderSounds (float* left, float* right, int numSamples, const std::vector<ekaterina::MidiEvent>& list);
    void renderWhole (float* left, float* right, int numSamples, const std::vector<ekaterina::MidiEvent>& list);
    void loadVoice (const juce::String& name, const std::function<bool()>& shouldCancel);
    void scanVoices();
    juce::File bounceVoice (int slice, juce::String& error);
    static constexpr double longestTail = 30.0;
    static constexpr double quietEnd = 3.0;
    juce::File voiceFolder (const juce::String& name) const;
    void loadPartner (const juce::String& name, const juce::String& withRecipe, int serial);
    int studioWanted() const;
    void followStudio();
    struct SpaceSlot
    {
        std::shared_ptr<ekaterina::SpaceKernel> kernel;
        std::vector<std::shared_ptr<ekaterina::SpaceKernel>> retired;
        juce::String key;
        uint32_t edge = 0;
    };
    void buildSpace (bool force);
    struct SpaceSource
    {
        juce::File file;
        bool isPlace = false;
    };
    SpaceSource spaceSource (int type, int place, const juce::String& mine) const;
    void updateSpace (SpaceSlot&, ekaterina::Engine&, const SpaceSource&, float length, bool force);
    Snapshot capture() const;
    void apply (const Snapshot& s);
    void remember();
    bool storeWave (int lfo, const ekaterina::Drawing& drawing);
    const Preset* find (const juce::String& name) const;
    bool knows (const juce::String& name) const;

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
        std::shared_ptr<ekaterina::Program> program;
        std::shared_ptr<const ekaterina::SampleSet> samples;
        std::shared_ptr<const ekaterina::SampleSet> studio;
    };

    std::vector<Preset> presets;
    juce::StringArray hiddenPresets;
    int listVersion = 0;
    int hostPrograms = 0;
    juce::File importRequest;
    juce::String importedName;
    std::array<ekaterina::Source, ekaterina::modulationTargets.size()> newestSource {};
    juce::String noticeText;
    juce::uint32 noticeTime = 0;
    std::array<std::atomic<uint8_t>, 128> noteLevels {};
    std::array<std::atomic<uint32_t>, 128> hits {};
    std::atomic<float> peak { 0.0f };
    Scope heard;
    std::atomic<float> pumpNow { 1.0f };
    juce::StringArray missingParameters;

    std::unique_ptr<ekaterina::Blend> blend = std::make_unique<ekaterina::Blend>();
    ekaterina::Engine& partner = blend->second;
    std::array<ekaterina::Decimator, 2> decimator;
    std::vector<float> wideLeft, wideRight;
    std::vector<ekaterina::MidiEvent> chunkEvents;
    std::atomic<bool> partnerOn { false };
    LoadedSound partnerSound;
    std::vector<LoadedSound> retiredPartners;
    uint32_t partnerEdge = 0;
    juce::String partnerRequest;
    juce::String partnerRecipe;
    int partnerSerial = 0;
    int partnerDone = 0;
    std::atomic<bool> spaceWaiting { false };

    std::array<std::atomic<float>*, ekaterina::vocalCount> vocalValues {};
    ekaterina::VocalPlayer vocal;
    std::array<std::atomic<float>*, ekaterina::moveDescriptions.size()> moveValues {};
    bool storeMoveLane (ekaterina::MoveKind kind, const ekaterina::MoveLane& lane);
    ekaterina::Moves moves;
    std::array<ekaterina::MoveLane, ekaterina::moveKinds> lanes;
    std::atomic<double> shownBar { -1.0 };
    std::vector<float> vocalLeft, vocalRight;
    std::vector<ekaterina::MidiEvent> soundEvents, partEvents;
    int samplesBefore = 0;
    std::vector<ekaterina::VocalInfo> voices;
    int voicesVersion = 0;
    std::shared_ptr<const ekaterina::VocalKit> voice;
    std::vector<std::shared_ptr<const ekaterina::VocalKit>> retiredVoices;
    uint32_t voiceEdge = 0;
    juce::String voiceRequest { defaultVoice };
    juce::String voiceLoaded;
    juce::String voiceError;
    int voiceSerial = 0;
    int voiceDone = 0;
    juce::File voiceImport;
    std::atomic<bool> voicesOpen { false };
    std::atomic<bool> voicesChanged { false };
    std::atomic<double> hostTempo { 124.0 };

    juce::CriticalSection spaceLock;
    SpaceSlot mainSpace;
    SpaceSlot partnerSpace;
    juce::String partnerSpaceFile;
    juce::String spaceFile;
    juce::File spaceRequest;
    std::atomic<double> engineRate { 48000.0 };

    std::atomic<int> qualityChoice { int (Quality::studioAlways) };
    bool doubled = false;
    double hostRate = 0.0;
    int hostBlock = 0;

    std::atomic<unsigned> layers { 0 };
    int loadedStudio = ekaterina::noStudio;
    juce::StringArray favorites;
    std::vector<Snapshot> history;
    int historyPlace = -1;
    std::array<Snapshot, 2> sides;
    std::array<bool, 2> sideFilled {};
    int side = 0;
    std::atomic<bool> gestureEnded { false };
    /** How the last singer was played (`vocalMode`, `vocalWhole`), kept while a spoken voice is chosen. */
    std::optional<std::pair<float, float>> sungSettings;
    std::atomic<bool> projectRestored { false };
    std::atomic<bool> spaceArrived { false };
    std::vector<ekaterina::MidiEvent> monoEvents;
    LoadedSound current;
    std::vector<LoadedSound> retired;
    uint32_t retiredEdge = 0;
    std::atomic<uint32_t> blockEdges { 0 };
    std::unique_ptr<LoaderThread> loaderThread;
    mutable juce::CriticalSection messageLock;
    std::array<ekaterina::Drawing, 2> waves;
    std::array<ekaterina::Drawing, 2> wavesToApply;
    juce::String loadMessage { "Loading..." };
    juce::String loadedName { defaultPreset };
    juce::String requestedName { defaultPreset };
    juce::String recipe;
    std::atomic<uint32_t> passWanted { 0 };
    std::atomic<uint32_t> passDone { 0 };
    std::optional<ExportInputs> exportReady;
    bool requestedApplyParameters = true;
    int requestSerial = 1;
    bool parametersWaiting = false;
    std::vector<std::pair<juce::String, float>> parametersToApply;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
