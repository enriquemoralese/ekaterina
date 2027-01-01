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

juce::StringArray spaceNames()
{
    juce::StringArray names { "Cloud" };
    for (const auto* shipped : ekaterina::shippedSpaces)
        names.add (shipped);
    names.addArray ({ "Mine", "-" });
    return names;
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
    if (id == "halfTimeLength")
        return juce::StringArray { "1 beat", "2 beats", "1 bar", "2 bars" }[juce::roundToInt (value)];
    if (id == "eq" || (id.startsWith ("eq") && id.endsWith ("On")))
        return value > 0.5f ? "On" : "Off";
    if (id.startsWith ("eq") && id.endsWith ("Slope"))
        return juce::String (12 * (1 + juce::roundToInt (value))) + " dB / oct";
    if (id.startsWith ("eq") && id.endsWith ("Q"))
        return "Q " + juce::String (value, 2);
    if (id.startsWith ("eq") && juce::String (d.unit) == "dB")
    {
        const auto decibels = id == "eqLevel" ? double (value) : ekaterina::eqDecibels (double (value));
        return decibels <= ekaterina::eqSilence ? juce::String ("Muted") : (decibels > 0.05 ? "+" : "") + juce::String (std::abs (decibels) < 0.05 ? 0.0 : decibels, 1) + " dB";
    }
    if (id == "spaceType")
        return spaceNames()[juce::roundToInt (value)];
    if (id == "spacePlace")
    {
        const int place = juce::roundToInt (value);
        return place == 0 ? juce::String ("None") : place <= int (ekaterina::authorSpaces.size()) ? juce::String (ekaterina::authorSpaces[size_t (place - 1)].name) : juce::String ("-");
    }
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
    if (id.startsWith ("env") && id.endsWith ("Attack") && value <= ekaterina::instantAttack)
        return "0 ms";
    if (juce::String (d.unit) == "s")
        return value < 1.0f ? juce::String (juce::roundToInt (value * 1000.0f)) + " ms" : juce::String (value, 2) + " s";
    if (id == "air")
        return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB";
    return juce::String (juce::roundToInt (value * 100.0f)) + " %";
}

/** What valueText writes for the EQ, read back when it is typed in the host. */
float eqValue (const ekaterina::ParameterDescription& d, const juce::String& text)
{
    const juce::String id (d.id);
    const auto written = text.trim().toLowerCase();
    const float number = written.trimCharactersAtStart ("q ").getFloatValue();
    if (id == "eq" || id.endsWith ("On"))
        return written == "on" || number > 0.5f ? 1.0f : 0.0f;
    if (id.endsWith ("Slope"))
        return number / 12.0f - 1.0f;
    if (id.endsWith ("Gain"))
        return written.startsWith ("mute") ? -ekaterina::eqReach : float (ekaterina::eqKnob (double (number)));
    return id.endsWith ("Freq") && written.containsChar ('k') ? 1000.0f * number : number;
}

juce::String drawingText (const ekaterina::Drawing& drawing) { return drawing.isEmpty() ? juce::String() : juce::JSON::toString (ekaterina::drawingToVar (drawing), true); }

juce::String vocalText (const ekaterina::VocalDescription& d, float value)
{
    const juce::String id (d.id);
    const int whole = juce::roundToInt (value);
    if (id == "vocalOn")
        return juce::StringArray { "Sound", "Samples", "Both" }[whole];
    if (id == "vocalMode")
        return juce::StringArray { "Keys", "Slices", "Chop" }[whole];
    if (id == "vocalKey")
        return juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }[whole];
    if (id == "vocalScale")
        return juce::StringArray { "Minor", "Major", "As sung" }[whole];
    if (id == "vocalSlice")
        return juce::String (whole + 1);
    if (id == "vocalSeed")
        return juce::String (whole);
    if (id == "vocalFormant")
        return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " st";
    if (id == "vocalLevel")
        return (value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB";
    if (id == "vocalSpeed")
        return juce::String (value, 2) + " x";
    if (id == "vocalAttack" || id == "vocalRelease")
        return value < 1.0f ? juce::String (value * 1000.0f, value < 0.01f ? 1 : 0) + " ms" : juce::String (value, 2) + " s";
    if (d.stepped)
        return value > 0.5f ? "On" : "Off";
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
    constexpr auto halfTime = ekaterina::indexOf (ekaterina::Extra::halfTime);
    constexpr auto eq = ekaterina::indexOf (ekaterina::Extra::eq);
    const auto addKnob = [&layout] (size_t i)
    {
        const auto& d = ekaterina::parameterDescriptions[i];
        auto texts = juce::AudioParameterFloatAttributes {}.withLabel (d.unit).withStringFromValueFunction ([d] (float value, int) { return valueText (d, value); });
        if (i >= eq && i < eq + ekaterina::eqKnobCount)
            texts = texts.withValueFromStringFunction ([d] (const juce::String& text) { return eqValue (d, text); });
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { d.id, isOriginal (d.id) ? 1 : i < ekaterina::namedCount ? 2 : i < halfTime ? 3 : i < eq ? 5 : i < eq + ekaterina::eqKnobCount ? 6 : i < ekaterina::indexOf (ekaterina::Extra::spacePlace) ? 7 : 8 },
            d.name,
            rangeOf (d),
            d.range.defaultValue,
            texts));
    };
    for (size_t i = 0; i < halfTime; ++i)
        addKnob (i);
    const auto addVocal = [&layout] (const ekaterina::VocalDescription& d, int version)
    {
        juce::NormalisableRange<float> range (d.minimum, d.maximum, d.stepped ? 1.0f : 0.0f);
        if (d.logarithmic)
            range.setSkewForCentre (std::sqrt (d.minimum * d.maximum));
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { d.id, version }, d.name, range, d.initial,
                                                                 juce::AudioParameterFloatAttributes {}.withStringFromValueFunction ([d] (float value, int) { return vocalText (d, value); })));
    };
    constexpr auto fit = size_t (ekaterina::Vocal::fit);
    for (size_t i = 0; i < fit; ++i)
        addVocal (ekaterina::vocalDescriptions[i], 4);
    for (size_t i = halfTime; i < ekaterina::parameterDescriptions.size(); ++i)
        addKnob (i);
    addVocal (ekaterina::vocalDescriptions[fit], 8);
    for (const auto& d : ekaterina::moveDescriptions)
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { d.id, 9 }, d.name, juce::NormalisableRange<float> (0.0f, 1.0f, d.stepped ? 1.0f : 0.0f), d.initial,
                                                                 juce::AudioParameterFloatAttributes {}.withStringFromValueFunction ([d] (float value, int)
                                                                 { return d.stepped ? juce::String (value > 0.5f ? "On" : "Off") : juce::String (juce::roundToInt (100.0f * value)) + " %"; })));
    return layout;
}
}

namespace
{
constexpr std::array<const char*, ekaterina::moveKinds> laneNames { "underwaterBars", "fullReverbBars" };

/** Every section as its first bar, the bar where it is over and its way: "0 8 clears". */
juce::String laneText (const ekaterina::MoveLane& lane)
{
    juce::StringArray all;
    for (const auto& s : lane)
        all.add (juce::String (s.from) + " " + juce::String (s.to) + (s.clears ? " clears" : " comes"));
    return all.joinIntoString (",");
}

ekaterina::MoveLane laneFrom (const juce::String& text)
{
    ekaterina::MoveLane lane;
    for (const auto& one : juce::StringArray::fromTokens (text, ",", {}))
        if (const auto parts = juce::StringArray::fromTokens (one, " ", {}); parts.size() == 3 && lane.size() < ekaterina::mostSections)
            lane.push_back ({ parts[0].getIntValue(), parts[1].getIntValue(), parts[2] == "clears" });
    return ekaterina::tidy (std::move (lane));
}

juce::File favoritesFile() { return ekaterina::installedDataFolder().getChildFile ("favorites.txt"); }

/** The recipe a project carries comes first; the installed preset is used when there is none or it cannot be built. */
ekaterina::LoadedProgram buildSound (const juce::String& name, const juce::String& recipe, const std::function<bool()>& shouldCancel, int studio)
{
    const auto data = ekaterina::installedDataFolder();
    const auto samples = data.getChildFile ("Samples");
    if (recipe.isNotEmpty())
    {
        const auto json = juce::JSON::parse (recipe);
        const auto base = json["category"].toString() == "Mine" ? usersounds::folder() : samples;
        const auto recording = json["samples"].toString();
        if (recording.isEmpty() || base.getChildFile (recording).isAChildOf (data))
            if (auto loaded = ekaterina::loadRecipe (recipe, base, ekaterina::SampleFormat::int16, shouldCancel, samples, studio); loaded.program != nullptr || (shouldCancel && shouldCancel()))
                return loaded;
    }
    const auto shipped = data.getChildFile ("Presets").getChildFile (name + ".json");
    const auto mine = usersounds::folder().getChildFile (name + ".json");
    const bool isMine = ! shipped.existsAsFile() && mine.existsAsFile();
    return ekaterina::loadPreset (isMine ? mine : shipped, isMine ? usersounds::folder() : samples, ekaterina::SampleFormat::int16, shouldCancel, samples, studio);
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
            const auto pass = owner.passWanted.load();
            juce::String name;
            juce::String kept;
            juce::File incoming;
            int serial = 0;
            {
                const juce::ScopedLock lock (owner.messageLock);
                std::swap (incoming, owner.importRequest);
                name = owner.requestedName;
                kept = owner.recipe;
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
                load (name, kept, serial);
            }
            owner.releaseRetiredPrograms();
            juce::File impulse;
            juce::String wantedPartner;
            juce::String keptPartner;
            int blendSerial = 0;
            bool partnerChanged = false;
            {
                const juce::ScopedLock lock (owner.messageLock);
                std::swap (impulse, owner.spaceRequest);
                wantedPartner = owner.partnerRequest;
                keptPartner = owner.partnerRecipe;
                blendSerial = owner.partnerSerial;
                partnerChanged = blendSerial != owner.partnerDone;
            }
            if (impulse != juce::File())
                acceptSpace (impulse);
            if (partnerChanged)
                owner.loadPartner (wantedPartner, keptPartner, blendSerial);
            followVoice();
            owner.followStudio();
            owner.buildSpace (false);
            owner.passDone = pass;
            wait (120);
        }
    }

private:
    void followVoice()
    {
        juce::File incoming;
        {
            const juce::ScopedLock lock (owner.messageLock);
            std::swap (incoming, owner.voiceImport);
        }
        if (incoming != juce::File())
        {
            const auto result = usersounds::importVoice (incoming, [this] { return threadShouldExit(); });
            if (threadShouldExit())
                return;
            owner.showNotice (result.error);
            if (result.error.isEmpty())
            {
                const juce::ScopedLock lock (owner.messageLock);
                owner.voiceRequest = result.name;
                ++owner.voiceSerial;
                owner.voicesChanged = true;
            }
            owner.triggerAsyncUpdate();
        }
        juce::String wanted;
        {
            const juce::ScopedLock lock (owner.messageLock);
            if (owner.blockHasEnded (owner.voiceEdge) && owner.vocal.kitInUse() == owner.voice.get())
                owner.retiredVoices.clear();
            const bool used = owner.voicesOpen || owner.samplesMode() > 0;
            if (used && (owner.voiceRequest != owner.voiceLoaded || owner.voiceSerial != owner.voiceDone))
                wanted = owner.voiceRequest;
        }
        if (wanted.isNotEmpty())
            owner.loadVoice (wanted, [this] { return threadShouldExit(); });
    }

    void acceptSpace (const juce::File& file)
    {
        const auto result = usersounds::importSpace (file);
        {
            const juce::ScopedLock lock (owner.messageLock);
            owner.noticeText = result.error.isEmpty() ? "Reverb loaded: " + result.name : result.error;
            owner.noticeTime = juce::Time::getMillisecondCounter();
            if (result.error.isNotEmpty())
                return;
            owner.spaceFile = result.name;
        }
        owner.spaceArrived = true;
        owner.triggerAsyncUpdate();
    }

    void load (const juce::String& name, const juce::String& kept, int serial)
    {
        int studio = ekaterina::studioFromPreset;
        {
            const juce::ScopedLock lock (owner.messageLock);
            if (! owner.requestedApplyParameters)
                studio = owner.studioWanted();
        }
        auto loaded = buildSound (name, kept, [this] { return threadShouldExit(); }, studio);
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
    for (size_t i = 0; i < ekaterina::vocalCount; ++i)
        vocalValues[i] = parameters.getRawParameterValue (ekaterina::vocalDescriptions[i].id);
    for (size_t i = 0; i < moveValues.size(); ++i)
        moveValues[i] = parameters.getRawParameterValue (ekaterina::moveDescriptions[i].id);
    for (auto* e : { &engine, &partner })
        e->setMoves (&moves);
    events.reserve (size_t (eventCapacity + reservedForReleases));
    scanVoices();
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

juce::StringArray Processor::families() { return { "Keys", "Pads", "Bells", "Synths", "Bass", "Duets" }; }

bool Processor::canBeSecond (const Preset& preset) { return ! preset.pair; }

void Processor::scanPresets()
{
    auto order = families();
    order.add ("Mine");
    const juce::StringArray first { "Soft Piano", "Ambient Piano", "Warm Pad", "Glass Pad" };
    std::vector<Preset> found;
    juce::StringArray away;
    for (const auto& folder : { ekaterina::installedDataFolder().getChildFile ("Presets"), usersounds::folder() })
        for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            const auto json = juce::JSON::parse (file.loadFileAsString());
            const auto category = json["category"].toString();
            const auto name = file.getFileNameWithoutExtension();
            if (bool (json["hidden"]))
                away.add (name);
            else if (std::none_of (found.begin(), found.end(), [&name] (const Preset& p) { return p.name == name; }))
                found.push_back ({ name, order.contains (category) ? category : juce::String ("Mine"), json["description"].toString(), json["blend"].toString().isNotEmpty() });
        }
    const auto rank = [&] (const Preset& p) { return order.indexOf (p.category) * 100 + (first.contains (p.name) ? first.indexOf (p.name) : 50); };
    std::sort (found.begin(), found.end(), [&rank] (const Preset& a, const Preset& b)
               { return rank (a) != rank (b) ? rank (a) < rank (b) : a.name.compareNatural (b.name) < 0; });
    if (found.empty())
        found.push_back ({ defaultPreset, "Keys", {} });
    {
        const juce::ScopedLock lock (messageLock);
        presets = std::move (found);
        hiddenPresets = away;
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

bool Processor::knows (const juce::String& name) const { return find (name) != nullptr || hiddenPresets.contains (name); }

void Processor::choosePreset (const juce::String& name)
{
    if (find (name) != nullptr && name != currentChoice())
        requestPreset (name, true);
}

void Processor::stepPreset (int direction)
{
    leaveSamplesOnly();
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

void Processor::requestPreset (const juce::String& name, bool applyParameters, const juce::String& withRecipe)
{
    {
        const juce::ScopedLock lock (messageLock);
        requestedName = name;
        recipe = withRecipe;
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
        recipe = loaded.recipe;
        if (requestedApplyParameters)
        {
            parametersToApply = loaded.parameters;
            wavesToApply = loaded.waves;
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
                                                                patch.pad.gainDb > ekaterina::silentDb, patch.shimmer.gainDb > ekaterina::silentDb, patch.fm.gainDb > ekaterina::silentDb,
                                                                patch.synth.gainDb > ekaterina::silentDb };
        unsigned bits = 0;
        for (size_t i = 0; i < present.size(); ++i)
            bits |= present[i] ? 1u << i : 0u;
        layers = bits;
        if (requestedApplyParameters)
            requestPartner (knows (loaded.partner) ? loaded.partner : juce::String());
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
    std::array<ekaterina::Drawing, 2> drawn;
    bool apply = false;
    juce::String added;
    juce::StringArray missing;
    {
        const juce::ScopedLock lock (messageLock);
        values.swap (parametersToApply);
        apply = parametersWaiting;
        if (apply)
            drawn = std::exchange (wavesToApply, {});
        added = std::exchange (importedName, {});
        if (! values.empty())
            missing = std::exchange (missingParameters, {});
        parametersWaiting = false;
    }
    if (voicesChanged.exchange (false))
    {
        scanVoices();
        leaveSpeech();
        setKnob ("vocalSlice", 0.0f);
        if (samplesMode() == 0)
            setKnob ("vocalOn", 1.0f);
        gestureEnded = true;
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
    if (apply)
        for (int i = 0; i < 2; ++i)
            setWave (i, drawn[size_t (i)]);
    if (spaceArrived.exchange (false))
    {
        setKnob ("spacePlace", 0.0f);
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

juce::String Processor::currentRecipe() const
{
    const juce::ScopedLock lock (messageLock);
    return recipe;
}

Processor::ExportInputs Processor::exportInputs() const
{
    const auto value = [this] (size_t i) { return rawValues[i]->load(); };
    const juce::ScopedLock lock (messageLock);
    return { requestSerial, studioWanted(), voiceSerial, partnerSerial,
             { juce::roundToInt (value (ekaterina::indexOf (ekaterina::Extra::spaceType))), juce::roundToInt (10.0f * value (ekaterina::indexOf ("spaceLength"))), samplesMode() > 0 ? 1 : 0, juce::roundToInt (engineRate.load()),
               juce::roundToInt (value (ekaterina::indexOf (ekaterina::Extra::spacePlace))) },
             voiceRequest, spaceFile };
}

void Processor::waitForSound()
{
    constexpr juce::uint32 longest = 30000;
    const auto start = juce::Time::getMillisecondCounter();
    for (auto wanted = exportInputs(); exportReady != wanted;)
    {
        const auto pass = ++passWanted;
        while (passDone.load() != pass)
        {
            loaderThread->notify();
            juce::Thread::sleep (1);
            if (juce::Time::getMillisecondCounter() - start > longest)
                return;
        }
        const auto now = exportInputs();
        if (now == wanted)
        {
            exportReady = spaceWaiting ? std::nullopt : std::optional (now);
            return;
        }
        wanted = now;
    }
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
    for (auto* v : { &wideLeft, &wideRight, &vocalLeft, &vocalRight })
        v->assign (room, 0.0f);
    chunkEvents.reserve (size_t (eventCapacity + reservedForReleases));
    soundEvents.reserve (size_t (eventCapacity + reservedForReleases) + 1);
    partEvents.reserve (size_t (eventCapacity + reservedForReleases));
    for (auto& d : decimator)
        d.reset();
    monoEvents.reserve (size_t (eventCapacity + reservedForReleases));
    engineRate = rate;
    buildSpace (true);
    engine.prepare (rate);
    blend->prepare (rate, room);
    vocal.prepare (rate);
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
    const auto bars = position->getTimeSignature();
    const double perBar = bars.hasValue() && bars->numerator > 0 && bars->denominator > 0 ? 4.0 * bars->numerator / bars->denominator : 4.0;
    moves.beatsPerBar = perBar;
    shownBar = position->getIsPlaying() && beat.hasValue() ? *beat / perBar : -1.0;
    const double bpm = position->getBpm().orFallback (hostTempo.load());
    if (std::isfinite (bpm) && bpm >= 10.0 && bpm <= 600.0)
        hostTempo = bpm;
    vocal.setTransport (hostTempo, beat.orFallback (0.0), position->getIsPlaying() && beat.hasValue());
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
        renderWhole (left, right, numSamples, list);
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

void Processor::renderWhole (float* left, float* right, int numSamples, const std::vector<ekaterina::MidiEvent>& list)
{
    if (numSamples <= int (vocalLeft.size()))
    {
        renderSounds (left, right, numSamples, list);
        return;
    }
    size_t next = 0;
    for (int done = 0; done < numSamples;)
    {
        const int chunk = std::min (numSamples - done, int (vocalLeft.size()));
        partEvents.clear();
        while (next < list.size() && (list[next].sample < done + chunk || done + chunk >= numSamples))
        {
            partEvents.push_back (list[next++]);
            partEvents.back().sample = std::max (0, partEvents.back().sample - done);
        }
        renderSounds (left + done, right + done, chunk, partEvents);
        done += chunk;
    }
}

void Processor::renderSounds (float* left, float* right, int numSamples, const std::vector<ekaterina::MidiEvent>& given)
{
    const int samples = samplesMode();
    const int before = std::exchange (samplesBefore, samples);
    const bool alone = samples == 1;
    if (alone || before == 1)
    {
        soundEvents.clear();
        if (alone && before != 1)
            soundEvents.push_back ({ 0, 0xB0, 123, 0 });
        for (const auto& e : given)
            if (alone && (e.status & 0xF0) == 0x90 && e.data2 > 0)
                for (auto* one : { &engine, &partner })
                    one->keyPlayed();
        for (const auto& e : given)
            if (const int type = e.status & 0xF0; ! alone || ! (type == 0x90 && e.data2 > 0))
                soundEvents.push_back (e);
    }
    const auto& list = alone || before == 1 ? soundEvents : given;
    if (samples == 0 && before != 0)
        vocal.releaseAll();
    if (samples == 0)
        for (const auto& e : given)
            vocal.follow (e);
    if (samples > 0 || ! vocal.isIdle() || vocal.isWaiting())
    {
        vocal.setBendRange (engine.parameters.bendRange.load (std::memory_order_relaxed));
        if (vocal.process (vocalLeft.data(), vocalRight.data(), numSamples, given.data(), samples > 0 ? int (given.size()) : 0))
            engine.setInsert (vocalLeft.data(), vocalRight.data());
    }
    engine.process (left, right, numSamples, list.data(), int (list.size()));
    blend->process (engine, left, right, numSamples, list.data(), list.size(), partnerOn.load (std::memory_order_acquire));
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (isNonRealtime())
        waitForSound();
    juce::ScopedNoDenormals noDenormals;
    blockEdges.fetch_add (1, std::memory_order_seq_cst);
    std::atomic_thread_fence (std::memory_order_seq_cst);
    const juce::ScopeGuard blockEnd { [this] { blockEdges.fetch_add (1, std::memory_order_seq_cst); } };
    const auto targets = ekaterina::parameterList (engine.parameters);
    followTransport();

    for (size_t i = 0; i < ekaterina::parameterDescriptions.size(); ++i)
        targets[i]->store (safeValue (ekaterina::parameterDescriptions[i], rawValues[i]->load (std::memory_order_relaxed)), std::memory_order_relaxed);

    for (size_t i = 0; i < ekaterina::vocalCount; ++i)
        vocal.set (i, vocalValues[i]->load (std::memory_order_relaxed));
    for (size_t i = 0; i < moveValues.size(); ++i)
        moves.setKnob (i, moveValues[i]->load (std::memory_order_relaxed));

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
    if (n > 0 && buffer.getNumChannels() > 0)
        heard.write (buffer.getReadPointer (0), buffer.getReadPointer (std::min (1, buffer.getNumChannels() - 1)), n);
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
    {
        const juce::ScopedLock lock (messageLock);
        saved.setProperty ("recipe", recipe, nullptr);
        saved.setProperty ("blend", partnerRequest, nullptr);
        saved.setProperty ("blendRecipe", partnerRecipe, nullptr);
        for (const auto* id : { "sungMode", "sungWhole" })
            saved.removeProperty (id, nullptr);
        if (sungSettings.has_value())
        {
            saved.setProperty ("sungMode", sungSettings->first, nullptr);
            saved.setProperty ("sungWhole", sungSettings->second, nullptr);
        }
    }
    saved.setProperty ("spaceFile", spaceName(), nullptr);
    saved.setProperty ("voice", voiceName(), nullptr);
    for (int i = 0; i < 2; ++i)
        saved.setProperty ("lfo" + juce::String (i + 1) + "Wave", drawingText (wave (i)), nullptr);
    for (size_t i = 0; i < ekaterina::moveKinds; ++i)
        saved.setProperty (laneNames[i], laneText (moveLane (ekaterina::MoveKind (i))), nullptr);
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
    const auto complete = [&restored] (const auto& d)
    {
        auto child = restored.getChildWithProperty ("id", juce::String (d.id));
        if (! child.isValid())
        {
            child = juce::ValueTree ("PARAM");
            child.setProperty ("id", d.id, nullptr);
            child.setProperty ("value", d.initial, nullptr);
            restored.appendChild (child, nullptr);
        }
        else if (! std::isfinite (float (child.getProperty ("value", d.initial))))
            child.setProperty ("value", d.initial, nullptr);
    };
    for (const auto& d : ekaterina::vocalDescriptions)
        complete (d);
    for (const auto& d : ekaterina::moveDescriptions)
        complete (d);
    const auto kept = restored.getProperty ("recipe").toString();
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
        needsLoading = isPlainPresetName (preset) && (preset != requestedName || (kept.isNotEmpty() && kept != recipe) || ! missingParameters.isEmpty());
    }
    parameters.replaceState (restored);
    for (int i = 0; i < 2; ++i)
    {
        ekaterina::Drawing drawing;
        const auto text = restored.getProperty ("lfo" + juce::String (i + 1) + "Wave").toString();
        if (text.isNotEmpty())
            ekaterina::drawingFromVar (juce::JSON::parse (text), drawing);
        storeWave (i, drawing);
    }
    for (size_t i = 0; i < ekaterina::moveKinds; ++i)
        storeMoveLane (ekaterina::MoveKind (i), laneFrom (restored.getProperty (laneNames[i]).toString()));
    setQuality (Quality (juce::jlimit (0, 2, int (restored.getProperty ("quality", 0)))));
    {
        const juce::ScopedLock lock (messageLock);
        const auto other = restored.getProperty ("blend").toString();
        const auto place = restored.getProperty ("spaceFile").toString();
        returnToPartner (isPlainPresetName (other) ? other : juce::String(), restored.getProperty ("blendRecipe").toString());
        spaceFile = isPlainPresetName (place) ? place : juce::String();
        const auto singer = restored.getProperty ("voice").toString();
        voiceRequest = isPlainPresetName (singer) ? singer : defaultVoice;
        const float mode = float (restored.getProperty ("sungMode", -1.0f));
        const float whole = float (restored.getProperty ("sungWhole", -1.0f));
        sungSettings.reset();
        if (mode >= 0.0f && mode <= 2.0f && whole >= 0.0f && whole <= 1.0f)
            sungSettings = std::pair (mode, whole);
    }
    if (needsLoading)
        requestPreset (preset, false, kept);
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
        requestPreset (juce::String (loadedName), false, juce::String (recipe));
}

void Processor::loadPartner (const juce::String& name, const juce::String& withRecipe, int serial)
{
    ekaterina::LoadedProgram loaded;
    if (name.isNotEmpty())
        loaded = buildSound (name, withRecipe, {}, ekaterina::studioFromPreset);
    const juce::ScopedLock lock (messageLock);
    if (serial != partnerSerial)
        return;
    partnerDone = serial;
    if (loaded.program != nullptr)
        partnerRecipe = loaded.recipe;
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
        for (size_t i = 0; i < partner.waves.size(); ++i)
            partner.waves[i].set (loaded.waves[i]);
        partnerSpaceFile = isPlainPresetName (loaded.spaceFile) ? loaded.spaceFile : juce::String();
        partnerOn = true;
    }
    retiredPartners.push_back (std::move (partnerSound));
    partnerSound = { std::move (loaded.program), std::move (loaded.samples), std::move (loaded.studio) };
    partner.publishProgram (partnerSound.program.get());
    partnerEdge = currentEdge();
}

void Processor::requestPartner (const juce::String& name, const juce::String& withRecipe)
{
    partnerRecipe = withRecipe;
    partnerRequest = name;
    ++partnerSerial;
}

void Processor::returnToPartner (const juce::String& name, const juce::String& withRecipe)
{
    if (name != partnerRequest || (withRecipe.isNotEmpty() && withRecipe != partnerRecipe))
        requestPartner (name, withRecipe);
}

void Processor::choosePartner (const juce::String& name)
{
    {
        const juce::ScopedLock lock (messageLock);
        requestPartner (knows (name) ? name : juce::String());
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

void Processor::choosePlace (int place)
{
    if (place > int (ekaterina::authorSpaces.size()))
        return;
    setKnob ("spacePlace", float (std::max (0, place)));
    if (place > 0)
        setKnob ("spaceLength", ekaterina::authorSpaces[size_t (place - 1)].seconds);
    gestureEnded = true;
    triggerAsyncUpdate();
}

Processor::SpaceSource Processor::spaceSource (int type, int place, const juce::String& mine) const
{
    if (type == mineSpace && place == 0)
        return { mine.isNotEmpty() ? usersounds::spacesFolder().getChildFile (mine + ".wav") : juce::File(), false };
    const auto name = ekaterina::shippedSpaceFile (type, place);
    return { name.isEmpty() ? juce::File() : ekaterina::installedDataFolder().getChildFile ("Samples").getChildFile ("spaces").getChildFile (name), place > 0 };
}

void Processor::updateSpace (SpaceSlot& slot, ekaterina::Engine& target, const SpaceSource& source, float length, bool force)
{
    if (blockHasEnded (slot.edge) && target.spaceInUse() == slot.kernel.get())
        slot.retired.clear();
    const double rate = engineRate.load();
    const auto key = source.file == juce::File() ? juce::String() : source.file.getFullPathName() + "|" + juce::String (length, 1) + "|" + juce::String (rate, 0);
    if (key == slot.key)
        return;
    if (! force && slot.retired.size() > 3)
    {
        spaceWaiting = true;
        return;
    }
    auto fresh = key.isEmpty() ? nullptr : ekaterina::loadSpace (source.file, rate, length, source.isPlace);
    slot.key = key;
    slot.retired.push_back (std::move (slot.kernel));
    slot.kernel = std::move (fresh);
    target.setSpace (slot.kernel.get());
    slot.edge = currentEdge();
}

void Processor::buildSpace (bool force)
{
    const juce::ScopedLock lock (spaceLock);
    spaceWaiting = false;
    const auto typeOf = [] (float value) { return juce::roundToInt (value); };
    updateSpace (mainSpace, engine, spaceSource (typeOf (rawValues[ekaterina::indexOf (ekaterina::Extra::spaceType)]->load()), typeOf (rawValues[ekaterina::indexOf (ekaterina::Extra::spacePlace)]->load()), spaceName()), rawValues[ekaterina::indexOf ("spaceLength")]->load(), force);
    juce::String mine;
    {
        const juce::ScopedLock names (messageLock);
        mine = partnerSpaceFile;
    }
    const auto place = partnerOn ? spaceSource (typeOf (partner.parameters.get (ekaterina::Extra::spaceType)), typeOf (partner.parameters.get (ekaterina::Extra::spacePlace)), mine) : SpaceSource();
    updateSpace (partnerSpace, partner, place, ekaterina::parameterList (partner.parameters)[ekaterina::indexOf ("spaceLength")]->load(), force);
}

void Processor::scanVoices()
{
    const juce::StringArray order { "Spoken", "Chops", "Oohs & Aahs", "Phrases", "Textures", "Mine" };
    std::vector<ekaterina::VocalInfo> found;
    for (const auto& place : { ekaterina::installedDataFolder().getChildFile ("Samples").getChildFile ("voices"), usersounds::voicesFolder() })
        for (const auto& folder : place.findChildFiles (juce::File::findDirectories, false))
            if (auto info = ekaterina::readVocalInfo (folder); info.name.isNotEmpty())
            {
                info.name = folder.getFileName();
                if (place == usersounds::voicesFolder())
                    info.kind = "Mine";
                found.push_back (std::move (info));
            }
    std::sort (found.begin(), found.end(), [&order] (const auto& a, const auto& b)
               { return a.kind != b.kind ? order.indexOf (a.kind) < order.indexOf (b.kind) : a.name.compareNatural (b.name) < 0; });
    {
        const juce::ScopedLock lock (messageLock);
        voices = std::move (found);
    }
    ++voicesVersion;
}

juce::File Processor::voiceFolder (const juce::String& name) const
{
    const auto shipped = ekaterina::installedDataFolder().getChildFile ("Samples").getChildFile ("voices").getChildFile (name);
    return shipped.isDirectory() ? shipped : usersounds::voicesFolder().getChildFile (name);
}

juce::String Processor::voiceName() const
{
    const juce::ScopedLock lock (messageLock);
    return voiceRequest;
}

std::shared_ptr<const ekaterina::VocalKit> Processor::voiceKit() const
{
    const juce::ScopedLock lock (messageLock);
    return voice;
}

juce::String Processor::voiceTrouble() const
{
    const juce::ScopedLock lock (messageLock);
    return voiceError;
}

void Processor::openVoices()
{
    voicesOpen = true;
    loaderThread->notify();
}

void Processor::loadVoice (const juce::String& name, const std::function<bool()>& shouldCancel)
{
    int serial = 0;
    {
        const juce::ScopedLock lock (messageLock);
        serial = voiceSerial;
    }
    juce::String error;
    std::shared_ptr<const ekaterina::VocalKit> fresh = ekaterina::loadVocal (voiceFolder (name), error, shouldCancel);
    if (shouldCancel())
        return;
    if (fresh == nullptr)
        showNotice (name + ": " + error);
    const juce::ScopedLock lock (messageLock);
    voiceDone = serial;
    voiceError = error;
    voiceLoaded = name;
    if (name != voiceRequest)
        return;
    retiredVoices.push_back (std::move (voice));
    voice = std::move (fresh);
    vocal.setKit (voice.get());
    voiceEdge = currentEdge();
}

void Processor::leaveSpeech()
{
    std::optional<std::pair<float, float>> sung;
    {
        const juce::ScopedLock lock (messageLock);
        if (std::any_of (voices.begin(), voices.end(), [this] (const auto& v) { return v.name == voiceRequest && v.isSpoken(); }))
            return;
        std::swap (sung, sungSettings);
    }
    if (! sung.has_value())
        return;
    setKnob ("vocalMode", sung->first);
    setKnob ("vocalWhole", sung->second);
}

void Processor::chooseVoice (const juce::String& name)
{
    bool speaks = false;
    bool spoke = false;
    {
        const juce::ScopedLock lock (messageLock);
        const auto named = [this] (const juce::String& wanted) { return std::find_if (voices.begin(), voices.end(), [&wanted] (const auto& v) { return v.name == wanted; }); };
        const auto next = named (name);
        if (next == voices.end())
            return;
        const auto last = named (voiceRequest);
        speaks = next->isSpoken();
        spoke = last != voices.end() && last->isSpoken();
        if (last != voices.end() && ! spoke)
            sungSettings.reset();
        voiceRequest = name;
    }
    if (speaks && ! spoke)
    {
        {
            const juce::ScopedLock lock (messageLock);
            if (! sungSettings.has_value())
                sungSettings = std::pair (knob ("vocalMode"), knob ("vocalWhole"));
        }
        setKnob ("vocalMode", 1.0f);
        setKnob ("vocalWhole", 1.0f);
    }
    else
        leaveSpeech();
    setKnob ("vocalSlice", 0.0f);
    if (samplesMode() == 0)
        setKnob ("vocalOn", 1.0f);
    openVoices();
    gestureEnded = true;
    triggerAsyncUpdate();
}

void Processor::importVoice (const juce::File& file)
{
    {
        const juce::ScopedLock lock (messageLock);
        voiceImport = file;
    }
    showNotice ("Listening to " + file.getFileName());
    openVoices();
}

bool Processor::deleteVoice (const juce::String& name)
{
    const auto folder = usersounds::voicesFolder().getChildFile (name);
    if (! isPlainPresetName (name) || ! folder.isDirectory() || ! folder.moveToTrash())
        return false;
    showNotice ("Moved to the Trash: " + name);
    scanVoices();
    if (name == voiceName())
        chooseVoice (defaultVoice);
    return true;
}

bool Processor::voiceIsCutByPhrase (const juce::String& name) const
{
    return juce::JSON::parse (voiceFolder (name).getChildFile ("map.json").loadFileAsString())["cutting"].toString() == "phrases";
}

void Processor::cutVoice (const juce::String& name, bool byPhrase)
{
    const auto map = usersounds::voicesFolder().getChildFile (name).getChildFile ("map.json");
    auto json = juce::JSON::parse (map.loadFileAsString());
    auto* object = json.getDynamicObject();
    if (object == nullptr || ! isPlainPresetName (name))
        return;
    object->setProperty ("cutting", byPhrase ? "phrases" : "notes");
    if (! map.replaceWithText (juce::JSON::toString (json)))
    {
        showNotice ("Could not write to the Ekaterina folder");
        return;
    }
    setKnob ("vocalSlice", 0.0f);
    {
        const juce::ScopedLock lock (messageLock);
        ++voiceSerial;
    }
    loaderThread->notify();
}

void Processor::playSlice (int slice)
{
    setKnob ("vocalSlice", float (slice));
    if (samplesMode() == 0)
        setKnob ("vocalOn", 1.0f);
    gestureEnded = true;
    triggerAsyncUpdate();
    vocal.audition (slice);
}

void Processor::leaveSamplesOnly()
{
    if (samplesMode() == 1)
        setKnob ("vocalOn", 0.0f);
}

juce::File Processor::bounceChop (juce::String& error) { return bounceVoice (-1, error); }

juce::File Processor::bouncePhrase (int slice, juce::String& error) { return bounceVoice (slice, error); }

juce::File Processor::bounceVoice (int slice, juce::String& error)
{
    std::shared_ptr<const ekaterina::VocalKit> kit;
    LoadedSound sound;
    {
        const juce::ScopedLock lock (messageLock);
        kit = voice;
        sound = current;
    }
    if (kit == nullptr || sound.program == nullptr || slice >= int (kit->slices.size()))
    {
        error = "The voice is still loading";
        return {};
    }
    const bool phrase = slice >= 0;
    std::shared_ptr<ekaterina::SpaceKernel> place;
    const double rate = engineRate.load();
    {
        const juce::ScopedLock lock (spaceLock);
        place = mainSpace.kernel;
    }
    const double bpm = hostTempo.load();
    const int step = doubled ? 2 : 1;
    const int bars = int (std::lround (8.0 * 60.0 / bpm * rate / step));
    const double spoken = phrase ? double (kit->slices[size_t (slice)].end - kit->slices[size_t (slice)].start) / kit->rate : 0.0;
    const double speed = double (knob ("vocalSpeed"));
    const double lasts = spoken / (knob ("vocalFit") > 0.5f ? speed * ekaterina::paceToFit (spoken / speed, bpm) : speed);
    const int length = phrase ? int (std::lround ((lasts + longestTail) * rate / step)) : bars;
    const int first = phrase ? 0 : length;
    const int shortest = phrase ? int (std::lround (lasts * rate / step)) : length;
    int quietSince = shortest;
    constexpr int block = 512;
    auto stage = std::make_unique<ekaterina::Engine>();
    auto singer = std::make_unique<ekaterina::VocalPlayer>();
    const auto targets = ekaterina::parameterList (stage->parameters);
    for (size_t i = 0; i < targets.size(); ++i)
        targets[i]->store (safeValue (ekaterina::parameterDescriptions[i], rawValues[i]->load()));
    for (size_t i = 0; i < stage->waves.size(); ++i)
        stage->waves[i].set (wave (int (i)));
    for (size_t i = 0; i < ekaterina::vocalCount; ++i)
        singer->set (i, vocalValues[i]->load());
    singer->set (ekaterina::Vocal::mode, phrase ? 1.0f : 2.0f);
    stage->prepare (rate);
    stage->publishProgram (sound.program.get());
    stage->setSpace (place.get());
    singer->prepare (rate);
    singer->setKit (kit.get());
    if (phrase)
        singer->audition (slice);
    std::array<ekaterina::Decimator, 2> thin;
    for (auto& d : thin)
        d.reset();
    juce::AudioBuffer<float> voiceBuffer (2, 2 * block);
    juce::AudioBuffer<float> wide (2, 2 * block);
    juce::AudioBuffer<float> made (2, length);
    made.clear();
    juce::AudioBuffer<float> out (2, block);
    const int late = doubled ? ekaterina::Decimator::latency : 0;
    const ekaterina::MidiEvent press { 0, 0x90, 60, 110 };
    for (int at = 0; at < first + length + late;)
    {
        const int count = std::min (block, first + length + late - at);
        const double beat = double (at) / double (bars) * 8.0;
        stage->setTransport (bpm, beat, true);
        singer->setTransport (bpm, beat, true);
        singer->process (voiceBuffer.getWritePointer (0), voiceBuffer.getWritePointer (1), step * count, &press, at == 0 && ! phrase ? 1 : 0);
        stage->setInsert (voiceBuffer.getReadPointer (0), voiceBuffer.getReadPointer (1));
        stage->process (wide.getWritePointer (0), wide.getWritePointer (1), step * count, nullptr, 0);
        for (int c = 0; c < 2; ++c)
        {
            if (doubled)
                thin[size_t (c)].process (wide.getReadPointer (c), out.getWritePointer (c), count);
            else
                out.copyFrom (c, 0, wide, c, 0, count);
            for (int i = 0; i < count; ++i)
                if (const int to = at + i - first - late; to >= 0)
                    made.setSample (c, to, out.getSample (c, i));
        }
        at += count;
        if (out.getMagnitude (0, count) >= 1.0e-4f)
            quietSince = std::max (shortest, at);
        if (phrase && at - quietSince > int (quietEnd * rate / step))
            break;
    }
    if (! (made.getMagnitude (0, length) > 1.0e-5f))
    {
        error = phrase ? "This phrase is silent" : "This chop is silent";
        return {};
    }
    int kept = length;
    if (phrase)
    {
        while (kept > shortest && std::max (std::abs (made.getSample (0, kept - 1)), std::abs (made.getSample (1, kept - 1))) < 1.0e-4f)
            --kept;
        const int closing = std::min (kept, int (0.02 * rate / step));
        made.applyGainRamp (kept - closing, closing, 1.0f, 0.0f);
    }
    const auto folder = usersounds::chopsFolder();
    const auto words = phrase ? juce::File::createLegalFileName (juce::String (kit->slices[size_t (slice)].name)).substring (0, 40).trim() : juce::String (juce::roundToInt (knob ("vocalSeed")));
    const auto pulse = juce::String (juce::roundToInt (bpm)) + " bpm";
    const auto file = folder.getNonexistentChildFile (phrase ? voiceName() + " - " + words + (knob ("vocalFit") > 0.5f ? " " + pulse : juce::String()) : voiceName() + " chop " + pulse + " " + words, ".wav", false);
    juce::WavAudioFormat wav;
    if (! folder.createDirectory())
    {
        error = "Could not write to the Ekaterina folder";
        return {};
    }
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate / step).withNumChannels (2).withBitsPerSample (24));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (made, 0, kept))
    {
        error = "Could not write to the Ekaterina folder";
        return {};
    }
    return file;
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

bool Processor::storeWave (int lfo, const ekaterina::Drawing& drawing)
{
    const juce::ScopedLock lock (messageLock);
    auto& now = waves[size_t (lfo)];
    if (now == drawing)
        return false;
    now = drawing;
    engine.waves[size_t (lfo)].set (drawing);
    return true;
}

void Processor::setWave (int lfo, const ekaterina::Drawing& drawing)
{
    if (storeWave (lfo, drawing))
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

ekaterina::MoveLane Processor::moveLane (ekaterina::MoveKind kind) const
{
    const juce::ScopedLock lock (messageLock);
    return lanes[size_t (kind)];
}

bool Processor::storeMoveLane (ekaterina::MoveKind kind, const ekaterina::MoveLane& lane)
{
    const auto clean = ekaterina::tidy (lane);
    const juce::ScopedLock lock (messageLock);
    if (lanes[size_t (kind)] == clean)
        return false;
    lanes[size_t (kind)] = clean;
    moves.set (kind, clean);
    return true;
}

void Processor::setMoveLane (ekaterina::MoveKind kind, const ekaterina::MoveLane& lane)
{
    if (storeMoveLane (kind, lane))
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

ekaterina::Drawing Processor::wave (int lfo) const
{
    const juce::ScopedLock lock (messageLock);
    return waves[size_t (lfo)];
}

void Processor::finishWave()
{
    gestureEnded = true;
    triggerAsyncUpdate();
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
    newestSource[target] = source;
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

juce::String Processor::movedBy (size_t target) const
{
    std::array<bool, size_t (ekaterina::Source::count)> moving {};
    int last = 0;
    for (int i = 1; i <= ekaterina::routeCount; ++i)
    {
        const auto id = "mod" + juce::String (i);
        const int from = juce::roundToInt (knob (id + "Source"));
        if (from <= 0 || from >= int (moving.size()) || size_t (juce::roundToInt (knob (id + "Target"))) != target || std::abs (knob (id + "Amount")) < 1.0e-6f)
            continue;
        moving[size_t (from)] = true;
        last = from;
    }
    if (last == 0)
        return {};
    if (const auto newest = size_t (newestSource[target]); moving[newest])
        last = int (newest);
    const auto count = std::count (moving.begin(), moving.end(), true);
    return ekaterina::sourceNames[size_t (last)] + (count > 1 ? " +" + juce::String (int (count) - 1) : juce::String());
}

void Processor::clearRoutes (size_t target, ekaterina::Source source)
{
    for (int i = 1; i <= ekaterina::routeCount; ++i)
        if (const auto id = "mod" + juce::String (i); size_t (juce::roundToInt (knob (id + "Target"))) == target && (source == ekaterina::Source::none || juce::roundToInt (knob (id + "Source")) == int (source)))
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
    {
        const juce::ScopedLock lock (messageLock);
        s.partner = partnerRequest;
        s.partnerRecipe = partnerRecipe;
        s.recipe = recipe;
        s.sung = sungSettings;
    }
    s.spaceFile = spaceName();
    s.voice = voiceName();
    s.waves = { wave (0), wave (1) };
    for (size_t i = 0; i < s.values.size(); ++i)
        s.values[i] = rawValues[i]->load();
    for (size_t i = 0; i < s.vocal.size(); ++i)
        s.vocal[i] = vocalValues[i]->load();
    for (size_t i = 0; i < ekaterina::moveKinds; ++i)
        s.moves[i] = moveLane (ekaterina::MoveKind (i));
    for (size_t i = 0; i < s.moveValues.size(); ++i)
        s.moveValues[i] = moveValues[i]->load();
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
    if (! knows (s.preset) && s.recipe.isEmpty())
    {
        showNotice (s.preset + " is no longer there");
        return;
    }
    for (size_t i = 0; i < s.values.size(); ++i)
        setKnob (ekaterina::parameterDescriptions[i].id, s.values[i]);
    for (size_t i = 0; i < s.vocal.size(); ++i)
        setKnob (ekaterina::vocalDescriptions[i].id, s.vocal[i]);
    for (size_t i = 0; i < ekaterina::moveKinds; ++i)
        setMoveLane (ekaterina::MoveKind (i), s.moves[i]);
    for (size_t i = 0; i < s.moveValues.size(); ++i)
        setKnob (ekaterina::moveDescriptions[i].id, s.moveValues[i]);
    for (int i = 0; i < 2; ++i)
        setWave (i, s.waves[size_t (i)]);
    {
        const juce::ScopedLock lock (messageLock);
        voiceRequest = s.voice;
        sungSettings = s.sung;
        returnToPartner (s.partner, s.partnerRecipe);
        spaceFile = s.spaceFile;
    }
    if (s.preset != currentChoice() || (s.recipe.isNotEmpty() && s.recipe != currentRecipe()))
        requestPreset (s.preset, false, s.recipe);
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
    const auto& last = sides[size_t (1 - side)];
    sides[size_t (side)].moves = last.moves;
    sides[size_t (side)].moveValues = last.moveValues;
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
    const auto kept = currentRecipe();
    const bool isMine = kept.isNotEmpty() ? juce::JSON::parse (kept)["category"].toString() == "Mine" : ! shipped.existsAsFile();
    auto json = juce::JSON::parse (kept.isNotEmpty() ? kept : (isMine ? usersounds::folder().getChildFile (from + ".json") : shipped).loadFileAsString());
    auto* object = json.getDynamicObject();
    if (object == nullptr || ! usersounds::folder().createDirectory())
    {
        showNotice ("Could not save the sound");
        return {};
    }
    const auto installed = usersounds::folder().getChildFile (from + ".json");
    const bool isNewest = kept.isEmpty() || ! installed.existsAsFile() || juce::JSON::toString (juce::JSON::parse (installed.loadFileAsString()), true) == kept;
    const auto name = isMine && wantedName == from && isNewest ? from : usersounds::availableName (wantedName);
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
    object->removeProperty ("hidden");
    object->setProperty ("description", "Made from " + from);
    object->setProperty ("parameters", juce::var (values.release()));
    object->setProperty ("blend", partnerName());
    object->setProperty ("spaceFile", spaceName());
    for (int i = 0; i < 2; ++i)
    {
        const auto drawing = wave (i);
        const juce::Identifier key ("lfo" + juce::String (i + 1) + "Wave");
        if (drawing.isEmpty())
            object->removeProperty (key);
        else
            object->setProperty (key, ekaterina::drawingToVar (drawing));
    }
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
