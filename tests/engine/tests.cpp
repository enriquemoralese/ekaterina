#include "Blend.h"
#include "Denormals.h"
#include "Engine.h"
#include "Synth.h"
#include "Tuning.h"
#include "Vocal.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace
{
std::atomic<bool> watchAllocations { false };
std::atomic<int> watchedAllocations { 0 };
}

void* operator new (std::size_t n)
{
    if (watchAllocations.load())
        watchedAllocations.fetch_add (1);
    if (void* p = std::malloc (n == 0 ? 1 : n))
        return p;
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

namespace
{
using namespace ekaterina;

int failures = 0;

void check (bool condition, const std::string& description)
{
    std::printf ("%s  %s\n", condition ? "PASS" : "FAIL", description.c_str());
    if (! condition)
        ++failures;
}

struct Fixture
{
    SampleSet set;
    Program program;
};

std::unique_ptr<Fixture> sineFixture (int root, double hz, double rate, double seconds, double phase = 0.0, float amplitude = 0.5f,
                                      int lowVelocity = 1, int highVelocity = 127, SampleFormat format = SampleFormat::float32)
{
    const auto length = static_cast<int64_t> (seconds * rate);
    std::vector<float> data (static_cast<size_t> (length));
    for (int64_t i = 0; i < length; ++i)
        data[size_t (i)] = amplitude * float (std::sin (2.0 * M_PI * hz * double (i) / rate + phase));
    auto f = std::make_unique<Fixture>();
    const float* channels[1] = { data.data() };
    auto z = makeZone (channels, 1, length, rate, format);
    z.rootNote = root;
    z.lowVelocity = lowVelocity;
    z.highVelocity = highVelocity;
    f->set.zones.push_back (std::move (z));
    f->program.samples = &f->set;
    return f;
}

struct Take
{
    std::vector<float> left;
    std::vector<float> right;
};

Take play (Engine& e, int samples, const std::vector<MidiEvent>& events, int block = 256)
{
    Take t;
    t.left.resize (size_t (samples));
    t.right.resize (size_t (samples));
    std::vector<MidiEvent> inBlock;
    inBlock.reserve (events.size());
    size_t next = 0;
    for (int start = 0; start < samples; start += block)
    {
        const int n = std::min (block, samples - start);
        inBlock.clear();
        while (next < events.size() && events[next].sample < start + n)
        {
            auto ev = events[next++];
            ev.sample -= start;
            inBlock.push_back (ev);
        }
        watchAllocations = true;
        e.process (t.left.data() + start, t.right.data() + start, n, inBlock.data(), int (inBlock.size()));
        watchAllocations = false;
    }
    return t;
}

void waitForProgram (Engine& e, double rate)
{
    std::vector<float> a (64);
    std::vector<float> b (64);
    for (int i = 0; i < int (rate / 64) && e.programInUse() == nullptr; ++i)
        e.process (a.data(), b.data(), 64, nullptr, 0);
}

double measuredFrequency (const std::vector<float>& x, double rate, size_t from, size_t to)
{
    double first = -1.0;
    double last = -1.0;
    int crossings = 0;
    for (size_t i = from + 1; i < to; ++i)
    {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = double (i - 1) + double (-x[i - 1]) / double (x[i] - x[i - 1]);
            if (first < 0.0)
                first = t;
            else
                ++crossings;
            last = t;
        }
    }
    return crossings > 0 ? rate * crossings / (last - first) : 0.0;
}

double cents (double measured, double expected) { return 1200.0 * std::log2 (measured / expected); }

float maxSecondDifference (const std::vector<float>& x)
{
    float m = 0.0f;
    for (size_t i = 2; i < x.size(); ++i)
        m = std::max (m, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
    return m;
}

void testCurve()
{
    check (tuning::curveCents (60) == 0.0 && tuning::curveCents (72) == 0.0, "curve: exact equal temperament up to C5 (MIDI 72)");
    check (std::abs (tuning::curveCents (84) - 4.0) < 1e-9, "curve: +4 cents at MIDI 84");
    check (tuning::curveCents (96) == 8.0 && tuning::curveCents (108) == 8.0, "curve: +8 cents cap from MIDI 96");
}

void testSampleTuning (double outputRate, int note, double correction)
{
    auto f = sineFixture (69, 440.0, 48000.0, 10.0);
    f->set.zones[0].centsCorrection = correction;
    Engine e;
    e.prepare (outputRate);
    e.publishProgram (&f->program);
    waitForProgram (e, outputRate);
    auto t = play (e, int (1.5 * outputRate), { { 0, 0x90, uint8_t (note), 100 } });
    const double expected = 440.0 * std::exp2 ((note - 69 + (correction + tuning::curveCents (note)) / 100.0) / 12.0);
    const double error = cents (measuredFrequency (t.left, outputRate, size_t (0.2 * outputRate), size_t (1.2 * outputRate)), expected);
    bool finite = true;
    for (auto v : t.left)
        finite = finite && std::isfinite (v);
    char text[160];
    std::snprintf (text, sizeof text, "sample tuning, note %d at %.1f kHz, correction %+.1f: error %.3f cents", note, outputRate / 1000.0, correction, error);
    check (finite && std::abs (error) < 0.5, text);
}

void testSynthTuning (int note)
{
    Program program;
    program.patch.sample.enabled = 0.0f;
    program.patch.halo.gainDb = 0.0f;
    program.patch.halo.detuneCents = 0.0f;
    program.patch.halo.brightness = 0.0f;
    program.patch.halo.attack = 0.001f;
    Engine e;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    auto t = play (e, 48000, { { 0, 0x90, uint8_t (note), 100 } });
    const double error = cents (measuredFrequency (t.left, 48000.0, 4800, 40000), tuning::frequencyHz (note));
    char text[160];
    std::snprintf (text, sizeof text, "synth halo follows the tuning curve, note %d: error %.3f cents", note, error);
    check (std::abs (error) < 0.5, text);
}

Engine& prepareEngine (Engine& e, const Program* program)
{
    e.parameters.attack = 5.0f;
    e.parameters.release = 0.05f;
    e.prepare (48000.0);
    e.publishProgram (program);
    waitForProgram (e, 48000.0);
    return e;
}

float jumpOfDifference (const Program* program, std::vector<MidiEvent> base, const std::vector<MidiEvent>& extra, int samples)
{
    Engine a;
    Engine b;
    prepareEngine (a, program);
    prepareEngine (b, program);
    auto withExtra = base;
    withExtra.insert (withExtra.end(), extra.begin(), extra.end());
    std::stable_sort (withExtra.begin(), withExtra.end(), [] (const MidiEvent& x, const MidiEvent& y) { return x.sample < y.sample; });
    auto ta = play (a, samples, withExtra);
    auto tb = play (b, samples, base);
    std::vector<float> difference (ta.left.size());
    for (size_t i = 0; i < difference.size(); ++i)
        difference[i] = ta.left[i] - tb.left[i];
    return maxSecondDifference (difference);
}

constexpr float clickLimit = 0.03f;

void checkNoClick (const char* scenario, const std::function<float (int)>& measure)
{
    float worst = 0.0f;
    for (int offset = 0; offset < 184; offset += 23)
        worst = std::max (worst, measure (offset));
    char text[200];
    std::snprintf (text, sizeof text, "no click: %s (worst d2 %.4f, limit %.2f)", scenario, worst, clickLimit);
    check (worst < clickLimit, text);
}

std::vector<MidiEvent> heldNotes (int count, int from, int spacing)
{
    std::vector<MidiEvent> events;
    for (int i = 0; i < count; ++i)
        events.push_back ({ from + i * spacing, 0x90, uint8_t (40 + i % 48), 100 });
    return events;
}

void testNoClicks()
{
    auto f = sineFixture (60, 261.6256, 48000.0, 2.0);
    auto shortSample = sineFixture (60, 261.6256, 48000.0, 78.25 / 261.6256);
    auto nearlyConstant = sineFixture (60, 0.1, 48000.0, 2.0, M_PI_2, 1.0f);
    const int length = 48000;
    const Program* p = &f->program;

    checkNoClick ("note start", [&] (int d) { return jumpOfDifference (p, {}, { { 1000 + d, 0x90, 60, 100 } }, length); });
    checkNoClick ("note-off", [&] (int d) { return jumpOfDifference (p, { { 0, 0x90, 60, 100 } }, { { 13000 + d, 0x80, 60, 0 } }, length); });
    checkNoClick ("repeating the same note", [&] (int d) { return jumpOfDifference (p, { { 0, 0x90, 60, 100 } }, { { 9000 + d, 0x90, 60, 100 } }, length); });
    checkNoClick ("all-notes-off", [&] (int d) { return jumpOfDifference (p, { { 0, 0x90, 60, 100 } }, { { 9000 + d, 0xB0, 123, 0 } }, length); });
    checkNoClick ("voice stealing", [&] (int d) {
        return jumpOfDifference (p, heldNotes (Engine::polyphony, 0, 7), { { 20000 + d, 0x90, 30, 100 } }, length);
    });
    checkNoClick ("hard steal with every slot full, all voices loud", [&] (int d) {
        auto base = heldNotes (Engine::polyphony, 0, 7);
        auto burst = heldNotes (Engine::slots - Engine::polyphony, 20000, 1);
        base.insert (base.end(), burst.begin(), burst.end());
        return jumpOfDifference (&nearlyConstant->program, base, { { 20060 + d, 0x90, 31, 100 } }, length);
    });
    checkNoClick ("end of the sample", [&] (int d) {
        Engine e;
        prepareEngine (e, &shortSample->program);
        return maxSecondDifference (play (e, length, { { d, 0x90, 60, 100 } }).left);
    });

    Engine e;
    prepareEngine (e, p);
    auto t = play (e, int (2.5 * 48000), { { 0, 0x90, 60, 100 }, { 2000, 0x80, 60, 0 } });
    bool finite = true;
    double sum = 0.0;
    for (auto v : t.left)
    {
        finite = finite && std::isfinite (v);
        sum += v;
    }
    check (finite, "finite output");
    check (std::abs (sum / double (t.left.size())) < 1e-3, "no DC");
    check (e.activeVoices() == 0, "every voice ends");
}

void testRepeatDoesNotExtendTail()
{
    auto f = sineFixture (60, 261.6256, 48000.0, 20.0);
    Engine e;
    e.parameters.release = 4.0f;
    e.prepare (48000.0);
    e.publishProgram (&f->program);
    waitForProgram (e, 48000.0);
    play (e, int (1.54 * 48000), { { 0, 0x90, 60, 100 }, { 48000, 0x90, 60, 100 }, { 50400, 0x80, 60, 0 } });
    check (e.activeVoices() == 1, "the repeated voice ends in 0.12 s even when a note-off arrives (" + std::to_string (e.activeVoices()) + " voices)");
}

void testPedalDuringLoad()
{
    auto f = sineFixture (60, 261.6256, 48000.0, 2.0);
    Engine e;
    e.prepare (48000.0);
    std::vector<float> a (64);
    std::vector<float> b (64);
    MidiEvent pedal { 0, 0xB0, 64, 127 };
    e.process (a.data(), b.data(), 64, &pedal, 1);
    e.publishProgram (&f->program);
    waitForProgram (e, 48000.0);
    auto t = play (e, 48000, { { 0, 0x90, 60, 100 }, { 100, 0x80, 60, 0 } });
    float level = 0.0f;
    for (size_t i = 46000; i < 48000; ++i)
        level = std::max (level, std::abs (t.left[i]));
    check (level > 0.05f, "a pedal pressed before loading still sustains");
}

void testBendRangeChange()
{
    auto f = sineFixture (69, 440.0, 48000.0, 3.0);
    Engine e;
    e.prepare (48000.0);
    e.publishProgram (&f->program);
    waitForProgram (e, 48000.0);
    play (e, 4800, { { 0, 0x90, 69, 100 }, { 10, 0xE0, 0x7F, 0x7F } });
    e.parameters.bendRange = 12.0f;
    auto t = play (e, 48000, {});
    const double expected = 440.0 * std::exp2 ((8191.0 / 8192.0 * 12.0) / 12.0);
    check (std::abs (cents (measuredFrequency (t.left, 48000.0, 4800, 40000), expected)) < 1.0, "changing the bend range during a bend updates the pitch");
}

void testInterpolatorEdges()
{
    SincInterpolator interpolator;
    std::vector<float> data (64, 1.0f);
    bool ok = true;
    for (float f : { 0.0f, 0.99999994f, 1.0f, std::nextafter (1.0f, 2.0f) })
        ok = ok && std::isfinite (interpolator.read (data.data(), 32, f)) && std::abs (interpolator.read (data.data(), 32, f) - 1.0f) < 1e-4f;
    check (ok, "interpolator stable with a fraction at the 1.0 edge");
}

Program fullPatch (const SampleSet* set)
{
    Program p;
    p.samples = set;
    p.patch.body.gainDb = -6.0f;
    p.patch.halo.gainDb = -12.0f;
    p.patch.glass.gainDb = -12.0f;
    p.patch.air.gainDb = -18.0f;
    p.patch.felt.enabled = 1.0f;
    p.patch.reverb.mix = 0.3f;
    p.patch.stereo.spread = 0.4f;
    p.patch.bell.gainDb = -12.0f;
    p.patch.bell.driftCents = 5.0f;
    p.patch.pad.gainDb = -12.0f;
    p.patch.shimmer.gainDb = -12.0f;
    p.patch.eq.presenceDb = -3.0f;
    p.patch.stereo.monoBelowHz = 180.0f;
    p.patch.amp.on = 1.0f;
    p.patch.degrade.rateHz = 6000.0f;
    p.patch.degrade.smooth = 0.6f;
    p.patch.degrade.bits = 12.0f;
    p.patch.degrade.driveDb = 6.0f;
    p.patch.degrade.noise = 0.1f;
    return p;
}

void testNoAllocations()
{
    const double rate = 48000.0;
    auto f = sineFixture (60, 261.6256, rate, 0.5);
    auto program = fullPatch (&f->set);
    program.patch.synth.gainDb = -12.0f;
    program.patch.synth.sub = 0.5f;
    program.patch.osc1.level = 1.0f;
    program.patch.osc2.level = 0.5f;
    Engine e;
    e.prepare (rate);
    e.publishProgram (&program);
    waitForProgram (e, rate);
    std::vector<MidiEvent> events;
    for (int i = 0; i < 200; ++i)
    {
        events.push_back ({ i * 50, 0x90, uint8_t (30 + i % 60), 90 });
        events.push_back ({ i * 50 + 25, 0xB0, 64, uint8_t (i % 2 ? 127 : 0) });
        events.push_back ({ i * 50 + 30, 0xE0, uint8_t (i % 128), uint8_t (i % 128) });
        events.push_back ({ i * 50 + 40, 0x80, uint8_t (30 + i % 60), 0 });
    }
    for (int i = 0; i < 150; ++i)
        events.push_back ({ 10000 + i, 0x90, uint8_t (20 + i % 80), 100 });
    std::stable_sort (events.begin(), events.end(), [] (const MidiEvent& x, const MidiEvent& y) { return x.sample < y.sample; });
    watchedAllocations = 0;
    play (e, int (rate), events);
    check (watchedAllocations.load() == 0, "zero memory allocations on the audio thread with every layer and the reverb on ("
                                               + std::to_string (watchedAllocations.load()) + ")");
}

void testVelocityLayers()
{
    const double rate = 48000.0;
    auto soft = sineFixture (60, 261.6256, rate, 1.0, 0.0, 0.2f, 1, 64);
    auto hard = sineFixture (60, 261.6256, rate, 1.0, M_PI_2, 0.6f, 65, 127);
    Fixture both;
    both.set.zones.push_back (std::move (soft->set.zones[0]));
    both.set.zones.push_back (std::move (hard->set.zones[0]));
    both.program.samples = &both.set;

    double previous = 0.0;
    double maxJump = 0.0;
    bool monotonic = true;
    for (int vel = 1; vel <= 127; ++vel)
    {
        Engine e;
        e.parameters.dynamics = 0.0f;
        e.prepare (rate);
        e.publishProgram (&both.program);
        waitForProgram (e, rate);
        auto t = play (e, 9600, { { 0, 0x90, 60, uint8_t (vel) } });
        double energy = 0.0;
        for (size_t i = 4800; i < 9600; ++i)
            energy += double (t.left[i]) * t.left[i];
        const double level = 10.0 * std::log10 (energy / 4800.0);
        if (vel > 1)
        {
            maxJump = std::max (maxJump, std::abs (level - previous));
            monotonic = monotonic && level >= previous - 0.01;
        }
        previous = level;
    }
    char text[160];
    std::snprintf (text, sizeof text, "smooth velocity layer crossfade: largest jump %.2f dB between neighbouring velocities", maxJump);
    check (maxJump < 1.0, text);
    check (monotonic, "level never drops as velocity rises");
}

void testProgramSwitch()
{
    const double rate = 48000.0;
    auto first = sineFixture (60, 261.6256, rate, 2.0);
    auto second = sineFixture (60, 261.6256, rate, 2.0, 0.0, 0.3f);
    Engine e;
    e.prepare (rate);
    e.publishProgram (&first->program);
    waitForProgram (e, rate);
    play (e, 2400, { { 0, 0x90, 60, 100 } });
    e.publishProgram (&second->program);
    auto t = play (e, 4800, {});
    check (e.programInUse() == &second->program, "the new program starts after the old voices are silenced");
    const double step = 2.0 * M_PI * 261.6256 / rate;
    check (maxSecondDifference (t.left) < float (3.0 * 0.5 * step * step) * 48.0f, "program switch without a click");
}

void testInt16Storage()
{
    auto reference = sineFixture (60, 261.6256, 48000.0, 1.0, 0.0, 0.4f, 1, 127, SampleFormat::float32);
    auto quantized = sineFixture (60, 261.6256, 48000.0, 1.0, 0.0, 0.4f, 1, 127, SampleFormat::int16);
    const auto& a = reference->set.zones[0];
    const auto& b = quantized->set.zones[0];
    double error = 0.0;
    double signal = 0.0;
    for (int64_t i = 0; i < a.length(); ++i)
    {
        const double x = a.pcm32[0][size_t (i + interpolationMargin)];
        const double y = double (b.pcm16[0][size_t (i + interpolationMargin)]) * b.scale;
        error += (x - y) * (x - y);
        signal += x * x;
    }
    const double snr = 10.0 * std::log10 (signal / error);
    char text[160];
    std::snprintf (text, sizeof text, "16-bit storage normalised per zone: %.1f dB signal to quantisation noise, %zu bytes against %zu",
                   snr, b.bytes(), a.bytes());
    check (snr > 90.0 && b.bytes() * 2 == a.bytes(), text);
}

void testIdleInSilence()
{
    auto f = sineFixture (60, 261.6256, 48000.0, 0.3);
    auto program = fullPatch (&f->set);
    Engine e;
    e.parameters.release = 0.05f;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    play (e, 48000 * 12, { { 0, 0x90, 60, 100 }, { 1000, 0x80, 60, 0 } });
    check (e.isIdle(), "the engine goes idle once voices and the reverb tail have died away");
    auto t = play (e, 4800, {});
    check (*std::max_element (t.left.begin(), t.left.end()) == 0.0f, "idle output is exact silence");
}

void testFullPatchIsStable()
{
    auto f = sineFixture (60, 261.6256, 48000.0, 2.0);
    auto program = fullPatch (&f->set);
    Engine e;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    std::vector<MidiEvent> events;
    for (int i = 0; i < 8; ++i)
        events.push_back ({ i * 10, 0x90, uint8_t (36 + i * 7), uint8_t (40 + i * 10) });
    events.push_back ({ 60000, 0xB0, 123, 0 });
    auto t = play (e, 48000 * 3, events);
    bool finite = true;
    float peak = 0.0f;
    for (size_t i = 0; i < t.left.size(); ++i)
    {
        finite = finite && std::isfinite (t.left[i]) && std::isfinite (t.right[i]);
        peak = std::max ({ peak, std::abs (t.left[i]), std::abs (t.right[i]) });
    }
    check (finite && peak < 4.0f, "every layer and the reverb together stay finite and bounded");
}
void testPartialStartsAtPhaseZero()
{
    PartialBank<4> bank;
    bank.add (1.0, 0.5f, 10.0, 1.0f, 1.0f, 1000.0, 48000.0);
    float l0 = 0.0f, r0 = 0.0f, l1 = 0.0f, r1 = 0.0f;
    bank.render (l0, r0);
    bank.render (l1, r1);
    const float expected = 0.5f * float (std::sin (2.0 * M_PI * 1000.0 / 48000.0));
    check (l0 == 0.0f && std::abs (l1 - expected) < 1.0e-4f, "a synthesized partial starts at phase zero on the note-on sample, at every sample rate");
}

void testHaloPairBeatsSlowly()
{
    Program program;
    program.patch.sample.enabled = 0.0f;
    program.patch.halo.gainDb = 0.0f;
    program.patch.halo.detuneCents = 5.0f;
    program.patch.halo.brightness = 0.0f;
    program.patch.halo.attack = 0.001f;
    program.patch.halo.sustain = 60.0f;
    Engine e;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    const int window = 960;
    auto t = play (e, 48000 * 6, { { 0, 0x90, 100, 100 } });
    std::vector<double> envelope;
    for (size_t start = 4800; start + size_t (window) <= t.left.size(); start += size_t (window))
    {
        double sum = 0.0;
        for (size_t i = start; i < start + size_t (window); ++i)
        {
            const double m = 0.5 * (double (t.left[i]) + double (t.right[i]));
            sum += m * m;
        }
        envelope.push_back (std::sqrt (sum / window));
    }
    double mean = 0.0;
    for (auto v : envelope)
        mean += v / double (envelope.size());
    const double frameRate = 48000.0 / window;
    double bestHz = 0.0;
    double bestPower = -1.0;
    for (double hz = 0.25; hz < 20.0; hz += 0.05)
    {
        double re = 0.0;
        double im = 0.0;
        for (size_t i = 0; i < envelope.size(); ++i)
        {
            re += (envelope[i] - mean) * std::cos (2.0 * M_PI * hz * double (i) / frameRate);
            im += (envelope[i] - mean) * std::sin (2.0 * M_PI * hz * double (i) / frameRate);
        }
        if (re * re + im * im > bestPower)
        {
            bestPower = re * re + im * im;
            bestHz = hz;
        }
    }
    char text[160];
    std::snprintf (text, sizeof text, "the halo pair beats slowly even at MIDI 100 with 5 cents of detune: %.2f Hz (limit 1.2)", bestHz);
    check (bestHz < 1.2, text);
}

void testHaloWidthAndHarmonics()
{
    auto render = [] (float width, float harmonics)
    {
        Program program;
        program.patch.sample.enabled = 0.0f;
        program.patch.halo.gainDb = 0.0f;
        program.patch.halo.attack = 0.001f;
        program.patch.halo.brightness = 1.0f;
        program.patch.halo.width = width;
        program.patch.halo.harmonics = harmonics;
        Engine e;
        e.prepare (48000.0);
        e.publishProgram (&program);
        waitForProgram (e, 48000.0);
        return play (e, 24000, { { 0, 0x90, 48, 100 } });
    };
    const auto centred = render (0.0f, 4.0f);
    float sideLevel = 0.0f;
    for (size_t i = 0; i < centred.left.size(); ++i)
        sideLevel = std::max (sideLevel, std::abs (centred.left[i] - centred.right[i]));
    check (sideLevel < 1.0e-6f, "halo width 0 is mono");

    const auto rich = render (0.5f, 8.0f);
    const auto plain = render (0.5f, 1.0f);
    const double f8 = 8.0 * tuning::frequencyHz (48);
    auto energyAt = [] (const std::vector<float>& x, double hz)
    {
        double re = 0.0;
        double im = 0.0;
        for (size_t i = 4800; i < x.size(); ++i)
        {
            re += x[i] * std::cos (2.0 * M_PI * hz * double (i) / 48000.0);
            im += x[i] * std::sin (2.0 * M_PI * hz * double (i) / 48000.0);
        }
        return re * re + im * im;
    };
    double richBest = 0.0;
    double plainBest = 0.0;
    for (double hz = f8 * 0.995; hz <= f8 * 1.03; hz += 0.5)
    {
        richBest = std::max (richBest, energyAt (rich.left, hz));
        plainBest = std::max (plainBest, energyAt (plain.left, hz));
    }
    check (richBest > 100.0 * plainBest, "halo harmonics reach the 8th partial only when asked");
}

void testFeltBypassAboveNyquist()
{
    auto f = sineFixture (108, 4186.009, 44100.0, 1.0);
    auto render = [&f] (bool felt)
    {
        Program program;
        program.samples = &f->set;
        program.patch.felt.enabled = felt ? 1.0f : 0.0f;
        program.patch.felt.softCutoff = 4.0f;
        program.patch.felt.hardCutoff = 30.0f;
        Engine e;
        e.prepare (44100.0);
        e.publishProgram (&program);
        waitForProgram (e, 44100.0);
        return play (e, 8000, { { 0, 0x90, 108, 127 } });
    };
    const auto with = render (true);
    const auto without = render (false);
    float difference = 0.0f;
    for (size_t i = 0; i < with.left.size(); ++i)
        difference = std::max (difference, std::abs (with.left[i] - without.left[i]));
    check (difference == 0.0f, "the felt filter steps aside when its cutoff would be above 18 kHz or 0.45 of the sample rate");
}

double energy (const std::vector<float>& x, size_t from, size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
        sum += double (x[i]) * double (x[i]);
    return sum;
}

Take playPatch (const Patch& patch, int samples, const std::vector<MidiEvent>& events)
{
    Program program;
    program.patch = patch;
    Engine e;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    return play (e, samples, events);
}

void testBellTailRingsAfterRelease()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.bell.gainDb = -6.0f;
    patch.halo.gainDb = -12.0f;
    patch.halo.attack = 0.5f;
    patch.halo.sustain = 8.0f;
    patch.halo.release = 0.3f;
    const std::vector<MidiEvent> events { { 0, 0x90, 72, 100 }, { 4800, 0x80, 72, 0 } };
    const auto ringing = playPatch (patch, 96000, events);
    patch.bell.tailRings = 0.0f;
    const auto damped = playPatch (patch, 96000, events);
    check (energy (ringing.left, 72000, 96000) > 1000.0 * energy (damped.left, 72000, 96000), "a bell's tail keeps blooming after the key is released");
}

void testPadLowsAreMonoAndVoicesEnd()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.pad.gainDb = -6.0f;
    patch.pad.attack = 0.2f;
    patch.pad.release = 1.0f;
    patch.pad.width = 1.0f;
    auto sideShare = [] (const Take& t)
    {
        double mid = 0.0;
        double side = 0.0;
        for (size_t i = 24000; i < 96000; ++i)
        {
            mid += std::pow (double (t.left[i] + t.right[i]), 2.0);
            side += std::pow (double (t.left[i] - t.right[i]), 2.0);
        }
        return side / mid;
    };
    const std::vector<MidiEvent> events { { 0, 0x90, 31, 60 } };
    const double wide = sideShare (playPatch (patch, 96000, events));
    patch.stereo.monoBelowHz = 400.0f;
    const double narrow = sideShare (playPatch (patch, 96000, events));
    check (narrow < 0.1 * wide, "the mono-lows control removes the side signal of a low pad note");

    Program program;
    program.patch = patch;
    Engine e;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    std::vector<MidiEvent> many;
    for (int i = 0; i < 120; ++i)
        many.push_back ({ i * 100, 0x90, uint8_t (24 + i % 80), 90 });
    for (int i = 0; i < 80; ++i)
        many.push_back ({ 20000 + i, 0x80, uint8_t (24 + i), 0 });
    const auto t = play (e, 48000 * 4, many);
    bool finite = true;
    for (float x : t.left)
        finite = finite && std::isfinite (x);
    check (finite && e.activeVoices() == 0, "120 pad notes with stealing stay finite and every voice ends after release");
}

void testShimmerSurvivesBendAndKeepsPolyphony()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.shimmer.gainDb = -6.0f;
    patch.shimmer.attack = 0.05f;
    patch.shimmer.motion = 0.0f;
    Program program;
    program.patch = patch;
    Engine e;
    e.parameters.bendRange = 24.0f;
    e.prepare (48000.0);
    e.publishProgram (&program);
    waitForProgram (e, 48000.0);
    const auto t = play (e, 96000, { { 0, 0x90, 96, 100 }, { 36000, 0xE0, 127, 127 }, { 48000, 0xE0, 0, 64 } });
    const double before = energy (t.left, 12000, 36000);
    const double after = energy (t.left, 72000, 96000);
    check (after > 0.5 * before, "shimmer partials come back after a bend past the top of the band");

    Engine crowded;
    crowded.prepare (48000.0);
    crowded.publishProgram (&program);
    waitForProgram (crowded, 48000.0);
    std::vector<MidiEvent> held;
    for (int i = 0; i < 64; ++i)
        held.push_back ({ i * 100, 0x90, uint8_t (30 + i), 90 });
    play (crowded, 24000, held);
    check (crowded.activeVoices() == Engine::polyphony, "64 held shimmer notes stay within the polyphony limit (" + std::to_string (crowded.activeVoices()) + ")");
}

void testPadMovesWithoutChangingPitch()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.pad.gainDb = -6.0f;
    patch.pad.attack = 0.05f;
    patch.pad.detuneCents = 0.0f;
    patch.pad.driftCents = 0.0f;
    patch.pad.cutoffHz = 300.0f;
    const auto t = playPatch (patch, 96000, { { 0, 0x90, 69, 100 } });
    check (std::abs (cents (measuredFrequency (t.left, 48000.0, 24000, 96000), tuning::frequencyHz (69))) < 0.5, "a pad with drift off plays exactly in tune");
}
}

double sineGainDb (double hz, double rate, const std::function<double (double)>& process)
{
    const int total = int (rate);
    double in = 0.0;
    double out = 0.0;
    for (int i = 0; i < total; ++i)
    {
        const double x = std::sin (2.0 * M_PI * hz * i / rate);
        const double y = process (x);
        if (i > total / 2)
        {
            in += x * x;
            out += y * y;
        }
    }
    return 10.0 * std::log10 (std::max (out, 1.0e-30) / in);
}

void testEllipticLowpass()
{
    const double rate = 48000.0;
    for (double edge : { 1760.0, 8000.0 })
    {
        const auto gain = [&] (double hz) {
            EllipticLowpass f;
            f.setup (edge, rate);
            return sineGainDb (hz, rate, [&f] (double x) { return f.process (x); });
        };
        const double pass = std::max (std::abs (gain (0.5 * edge)), std::abs (gain (0.95 * edge)));
        const double stop = std::max (gain (1.25 * edge), gain (1.6 * edge));
        check (pass < 0.2 && stop < -80.0, "elliptic lowpass at " + std::to_string (int (edge)) + " Hz: passband within 0.2 dB ("
                                               + std::to_string (pass) + "), at least 80 dB down from 1.25x the edge (" + std::to_string (stop) + ")");
    }
}

void testColorLoudnessMatched()
{
    Patch patch;
    patch.amp.on = 1.0f;
    patch.degrade.driveDb = 12.0f;
    calibrateColor (patch);
    Degrade degrade;
    Amp amp;
    degrade.configure (patch.degrade, 48000.0);
    amp.configure (patch.amp, 48000.0);
    const int total = 48000;
    std::vector<float> l (static_cast<size_t> (total));
    std::vector<float> r (static_cast<size_t> (total));
    const double amplitude = std::pow (10.0, -18.0 / 20.0) * std::sqrt (2.0 / 3.0);
    for (int i = 0; i < total; ++i)
    {
        const double t = i / 48000.0;
        l[size_t (i)] = float (amplitude * (std::sin (2.0 * M_PI * 196.0 * t) + std::sin (2.0 * M_PI * 293.66 * t) + std::sin (2.0 * M_PI * 466.16 * t)));
    }
    const std::vector<float> dry = l;
    r = l;
    amp.process (l.data(), r.data(), total);
    degrade.process (l.data(), r.data(), total);
    double in = 0.0;
    double out = 0.0;
    for (int i = total / 4; i < total; ++i)
    {
        in += double (dry[size_t (i)]) * dry[size_t (i)];
        out += double (l[size_t (i)]) * l[size_t (i)];
    }
    const double change = 10.0 * std::log10 (out / in);
    check (std::abs (change) < 1.0, "amp and degrade drive switched on change the level by less than 1 dB (" + std::to_string (change) + " dB)");
}

void testColorLevelIsKept()
{
    const auto level = [] (float levelDb) {
        Patch patch;
        patch.amp.on = 1.0f;
        patch.amp.levelDb = levelDb;
        calibrateColor (patch);
        Amp amp;
        amp.configure (patch.amp, 48000.0);
        return sineGainDb (440.0, 48000.0, [&amp] (double x) {
            float l = float (0.1 * x);
            float r = l;
            amp.process (&l, &r, 1);
            return 10.0 * double (l);
        });
    };
    const double raised = level (6.0f) - level (0.0f);
    const double lowered = level (-12.0f) - level (0.0f);
    check (std::abs (raised - 6.0) < 0.1 && std::abs (lowered + 12.0) < 0.1,
           "amp level survives loudness calibration (+6 dB gives " + std::to_string (raised) + ", -12 dB gives " + std::to_string (lowered) + ")");
}

void testDenormalGuard()
{
    volatile double tiny = 1.0e-300;
    volatile double scale = 1.0e-10;
    volatile double result = tiny * scale;
    const bool before = result != 0.0;
    bool inside = true;
    {
        const DenormalGuard guard;
        result = tiny * scale;
        inside = result != 0.0;
    }
    result = tiny * scale;
    const bool after = result != 0.0;
    check (before && ! inside && after, "denormals flush to zero inside the engine's guard and come back after it");
}

void testDegradeSilentInSilence()
{
    Patch::Degrade d;
    d.rateHz = 4400.0f;
    d.smooth = 0.5f;
    d.bits = 6.0f;
    d.noise = 1.0f;
    Degrade degrade;
    degrade.configure (d, 48000.0);
    std::vector<float> l (4096, 0.0f);
    std::vector<float> r (4096, 0.0f);
    degrade.process (l.data(), r.data(), 4096);
    float peak = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
        peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
    check (peak == 0.0f, "degrade with bits, dither and noise adds nothing to silence");
}

Patch fmPatch()
{
    Patch p;
    p.sample.enabled = 0.0f;
    p.fm.gainDb = 0.0f;
    p.fm.detuneCents = 0.0f;
    p.fm1 = { 0.8f, 1.0f, 3.5f, 1.5f, 2.0f, 0.3f, 6.0f };
    p.fm2 = { 0.4f, 2.0f, 5.4f, 1.0f, 1.0f, 0.2f, 4.0f };
    return p;
}

float rms (const std::vector<float>& x, size_t from, size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
        sum += double (x[i]) * double (x[i]);
    return float (std::sqrt (sum / double (to - from)));
}

double toneLevel (const std::vector<float>& x, double hz, double rate, size_t from, size_t to)
{
    double re = 0.0;
    double im = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        const double window = 0.5 - 0.5 * std::cos (2.0 * M_PI * double (i - from) / double (to - from));
        re += window * double (x[i]) * std::cos (2.0 * M_PI * hz * double (i) / rate);
        im += window * double (x[i]) * std::sin (2.0 * M_PI * hz * double (i) / rate);
    }
    return std::sqrt (re * re + im * im) / double (to - from);
}

struct Rig
{
    Program program;
    Engine engine;

    explicit Rig (const Patch& patch, double rate = 48000.0)
    {
        program.patch = patch;
        engine.prepare (rate);
        engine.publishProgram (&program);
        waitForProgram (engine, rate);
    }
};

void testFmIsInharmonicTunedAndEnds()
{
    Rig rig (fmPatch());
    const double f = 440.0;
    auto t = play (rig.engine, 48000 * 2, { { 0, 0x90, 69, 100 } });
    const double carrier = toneLevel (t.left, f, 48000.0, 9600, 57600);
    const double side = toneLevel (t.left, 2.5 * f, 48000.0, 9600, 57600);
    const double gap = toneLevel (t.left, 1.6 * f, 48000.0, 9600, 57600);
    check (carrier > 100.0 * gap && side > 0.1 * carrier, "FM bell has its carrier in tune and a strong inharmonic sideband");
    play (rig.engine, 48000 * 20, { { 0, 0x80, 69, 0 } });
    check (rig.engine.activeVoices() == 0 && rig.engine.isIdle(), "FM voices end by themselves and the engine goes idle");
}

void testFmStaysBelowNyquist()
{
    auto patch = fmPatch();
    patch.fm1.index = 12.0f;
    patch.fm1.indexSustain = 1.0f;
    patch.fm.touch = 0.0f;
    for (int note : { 96, 108, 120 })
    {
        Rig rig (patch);
        const auto t = play (rig.engine, 24000, { { 0, 0x90, uint8_t (note), 127 } });
        const double f = tuning::frequencyHz (note);
        double folded = 0.0;
        for (double hz = 100.0; hz < 0.8 * f; hz += 41.0)
        {
            bool expected = false;
            for (int k = -12; k <= 12; ++k)
                for (const auto* pair : { &patch.fm1, &patch.fm2 })
                    expected = expected || std::abs (std::abs (pair->ratio + k * pair->modRatio) * f - hz) < 60.0;
            if (! expected)
                folded = std::max (folded, toneLevel (t.left, hz, 48000.0, 4800, 24000));
        }
        check (folded < 0.01 * double (rms (t.left, 4800, 24000)), "FM at full index does not fold back, note " + std::to_string (note));
    }
}

void setEveryEffect (Parameters& p)
{
    p.drive = 0.6f;
    p.lofi = 0.5f;
    p.lofiGrit = 0.8f;
    p.tape = 0.7f;
    p.chorus = 0.6f;
    p.echo = 0.5f;
    p.echoRepeats = 1.0f;
    p.space = 0.4f;
    p.spaceLength = 3.0f;
    p.pump = 0.8f;
    p.air = 6.0f;
    p.width = 1.5f;
}

void testEveryEffectIsHeardAndSafe()
{
    const std::vector<MidiEvent> note { { 0, 0x90, 60, 100 } };
    auto wide = fmPatch();
    wide.fm.detuneCents = 12.0f;
    Rig plain (wide);
    const auto reference = play (plain.engine, 48000, note);
    const std::vector<std::pair<const char*, float>> settings { { "drive", 0.6f }, { "lofi", 0.6f }, { "tape", 0.6f }, { "chorus", 0.6f }, { "echo", 0.6f },
                                                                { "space", 0.6f }, { "pump", 0.8f }, { "air", 9.0f }, { "width", 0.0f }, { "tone", 700.0f } };
    for (const auto& [id, value] : settings)
    {
        Rig rig (wide);
        parameterById (rig.engine.parameters, id)->store (value);
        const auto t = play (rig.engine, 48000, note);
        std::vector<float> change (t.left.size());
        for (size_t i = 0; i < change.size(); ++i)
            change[i] = t.left[i] - reference.left[i];
        check (rms (change, 0, change.size()) > 0.05f * rms (reference.left, 0, change.size()), std::string ("the ") + id + " control changes the sound");
    }

    for (const char* id : { "drive", "lofi", "tape", "chorus", "echo", "space", "spaceLength", "pump", "air", "width", "tone", "echoTime" })
    {
        Rig rig (wide);
        rig.engine.parameters.echo = 0.4f;
        const auto& range = std::find_if (parameterDescriptions.begin(), parameterDescriptions.end(), [id] (const auto& d) { return std::string (id) == d.id; })->range;
        float worst = 0.0f;
        for (int turn = 0; turn < 24; ++turn)
        {
            parameterById (rig.engine.parameters, id)->store (range.minimum + float ((turn * 5) % 7) / 6.0f * (range.maximum - range.minimum));
            for (float v : play (rig.engine, 4800, { { 0, 0x90, uint8_t (45 + turn), 110 }, { 3000, 0x80, uint8_t (45 + turn), 0 } }).left)
                worst = std::max (worst, std::isfinite (v) ? std::abs (v) : 1.0e9f);
        }
        check (worst < 3.0f, std::string ("jumping the ") + id + " control never spikes, peak " + std::to_string (worst));
    }

    Rig all (fmPatch());
    setEveryEffect (all.engine.parameters);
    watchedAllocations = 0;
    float peak = 0.0f;
    bool finite = true;
    for (int turn = 0; turn < 40; ++turn)
    {
        const float x = float (turn % 7) / 6.0f;
        for (const char* id : { "drive", "lofi", "tape", "chorus", "echo", "pump", "lofiGrit", "driveTone", "tapeAge", "chorusRate" })
            parameterById (all.engine.parameters, id)->store (x);
        all.engine.parameters.echoTime = float (turn % 8);
        all.engine.setTransport (60.0 + 5.0 * turn, turn, turn % 2 == 0);
        const auto t = play (all.engine, 9600, { { 0, 0x90, uint8_t (40 + turn), 110 }, { 6000, 0x80, uint8_t (40 + turn), 0 } });
        for (float v : t.left)
        {
            finite = finite && std::isfinite (v);
            peak = std::max (peak, std::abs (v));
        }
    }
    check (watchedAllocations.load() == 0, "effects never allocate while every control moves");
    check (finite && peak < 1.5f, "effects stay finite and bounded while every control moves, peak " + std::to_string (peak));
}

void testEffectsGoIdle()
{
    Rig rig (fmPatch());
    setEveryEffect (rig.engine.parameters);
    rig.engine.parameters.echoRepeats = 0.4f;
    play (rig.engine, 48000, { { 0, 0x90, 60, 100 }, { 4800, 0xB0, 120, 0 } });
    play (rig.engine, 48000 * 25, {});
    check (rig.engine.isIdle(), "echo and reverb tails end and the engine goes idle");
}

void testEchoFollowsTempo()
{
    auto patch = fmPatch();
    patch.fm1.decay = 0.02f;
    patch.fm2.decay = 0.02f;
    for (double bpm : { 90.0, 140.0 })
    {
        Program program;
        program.patch = patch;
        Engine e;
        e.prepare (48000.0);
        e.setTransport (bpm, 0.0, false);
        e.parameters.echo = 1.0f;
        e.parameters.echoTime = 5.0f;
        e.publishProgram (&program);
        waitForProgram (e, 48000.0);
        const auto t = play (e, 48000, { { 0, 0x90, 72, 120 } });
        const auto beat = size_t (48000.0 * 60.0 / bpm);
        check (rms (t.left, beat, beat + 960) > 20.0f * rms (t.left, beat - 1500, beat - 200), "a quarter-note echo lands on the beat at " + std::to_string (int (bpm)) + " bpm");
    }
}

void testKnobsMoveSynthLayers()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.pad.gainDb = -12.0f;
    patch.pad.attack = 1.0f;
    const auto early = [&patch] (float attack)
    {
        Rig rig (patch);
        rig.program.baseAttack = 5.0f;
        rig.program.baseRelease = 1.0f;
        rig.engine.parameters.attack = attack;
        const auto t = play (rig.engine, 12000, { { 0, 0x90, 60, 100 } });
        return rms (t.left, 0, 12000);
    };
    check (early (0.5f) > 3.0f * early (5.0f), "the Attack knob reaches pads");
    Rig slow (patch);
    slow.program.baseAttack = 5.0f;
    slow.engine.parameters.attack = Parameters::attackRange.maximum;
    const auto held = play (slow.engine, 48000 * 6, { { 0, 0x90, 60, 100 } });
    Rig normal (patch);
    const auto plain = play (normal.engine, 48000 * 6, { { 0, 0x90, 60, 100 } });
    check (rms (held.left, 48000 * 5, 48000 * 6) > 0.6f * rms (plain.left, 48000 * 5, 48000 * 6), "the Attack knob at its maximum still lets a pad arrive");
}

void testLoudChordsStayBelowFullScale()
{
    auto patch = fmPatch();
    patch.master.gainDb = 18.0f;
    Rig rig (patch);
    std::vector<MidiEvent> chord;
    for (int note : { 48, 52, 55, 60, 64, 67, 72, 79 })
        chord.push_back ({ 0, 0x90, uint8_t (note), 127 });
    const auto t = play (rig.engine, 48000 * 3, chord);
    float peak = 0.0f;
    for (size_t i = 0; i < t.left.size(); ++i)
        peak = std::max ({ peak, std::abs (t.left[i]), std::abs (t.right[i]) });
    check (peak > 0.8f && peak < 0.9f, "a loud eight-note chord is held under full scale, peak " + std::to_string (peak));
}

void testChoirHasFormants()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.pad.gainDb = -6.0f;
    patch.pad.attack = 0.01f;
    patch.pad.cutoffHz = 9000.0f;
    patch.pad.motion = 0.0f;
    patch.pad.detuneCents = 0.0f;
    patch.pad.driftCents = 0.0f;
    patch.pad.formant = 1.0f;
    const auto ratio = [&patch] (float vowel)
    {
        patch.pad.vowel = vowel;
        Rig rig (patch);
        const auto t = play (rig.engine, 48000, { { 0, 0x90, 45, 100 } });
        return toneLevel (t.left, 770.0, 48000.0, 9600, 48000) / toneLevel (t.left, 330.0, 48000.0, 9600, 48000);
    };
    check (ratio (1.0f) > 3.0 * ratio (0.0f), "the vowel control moves the choir's formants");
}

void setRoute (Parameters& p, int slot, Source source, size_t target, float amount)
{
    p.extra[size_t (Extra::routes) + size_t (3 * slot)] = float (int (source));
    p.extra[size_t (Extra::routes) + size_t (3 * slot + 1)] = float (target);
    p.extra[size_t (Extra::routes) + size_t (3 * slot + 2)] = amount;
}

void setExtra (Parameters& p, Extra e, float value) { p.extra[size_t (e)] = value; }

Patch purePatch()
{
    Patch patch;
    patch.sample.enabled = 0.0f;
    patch.fm.gainDb = -6.0f;
    patch.fm.detuneCents = 0.0f;
    patch.fm1.level = 1.0f;
    patch.fm1.decay = 0.0f;
    return patch;
}

void testGlideAndMono()
{
    Rig rig (purePatch());
    setExtra (rig.engine.parameters, Extra::glide, 0.4f);
    setExtra (rig.engine.parameters, Extra::voiceMode, 1.0f);
    const auto t = play (rig.engine, 48000 * 3, { { 0, 0x90, 57, 100 }, { 48000, 0x90, 69, 100 }, { 96000, 0x80, 69, 0 } });
    const double middle = measuredFrequency (t.left, 48000.0, 48000 + 8600, 48000 + 10600);
    check (middle > 290.0 && middle < 335.0, "glide passes through the notes in between: " + std::to_string (middle) + " Hz");
    check (std::abs (cents (measuredFrequency (t.left, 48000.0, 48000 + 28000, 48000 + 46000), 440.0)) < 3.0, "glide lands on the played note");
    check (std::abs (cents (measuredFrequency (t.left, 48000.0, 96000 + 28000, 96000 + 46000), 220.0)) < 3.0, "mono mode returns to the note still held");
    check (rig.engine.activeVoices() == 1, "mono mode keeps one voice");
}

void testMpeBendsOneNote()
{
    Rig rig (purePatch());
    setExtra (rig.engine.parameters, Extra::mpe, 1.0f);
    const int up = 8192 + int (std::lround (8192.0 * 12.0 / 48.0));
    const auto t = play (rig.engine, 48000, { { 0, 0x91, 57, 100 }, { 0, 0x92, 64, 100 }, { 4800, 0xE1, uint8_t (up & 127), uint8_t (up >> 7) } });
    const auto level = [&t] (double hz) { return toneLevel (t.left, hz, 48000.0, 12000, 48000); };
    check (level (440.0) > 20.0 * level (220.0), "an MPE bend moves the note on its own channel by an octave");
    check (level (329.63) > 20.0 * level (659.26), "an MPE bend leaves the other note alone");
}

void testWheelAddsVibrato()
{
    Rig rig (purePatch());
    const auto t = play (rig.engine, 96000, { { 0, 0x90, 69, 100 }, { 48000, 0xB0, 1, 127 } });
    double low = 1.0e9;
    double high = 0.0;
    for (size_t at = 52800; at + 1920 < 91200; at += 960)
    {
        const double hz = measuredFrequency (t.left, 48000.0, at, at + 1920);
        low = std::min (low, hz);
        high = std::max (high, hz);
    }
    check (std::abs (cents (measuredFrequency (t.left, 48000.0, 9600, 43200), 440.0)) < 1.0, "the wheel at rest leaves the pitch alone");
    check (cents (high, low) > 20.0 && cents (high, low) < 60.0, "the wheel adds vibrato without any setup: " + std::to_string (cents (high, low)) + " cents");

    const auto turnsPerSecond = [] (float lfoRate, Source source)
    {
        Rig r (purePatch());
        setExtra (r.engine.parameters, Extra::lfo1Rate, lfoRate);
        setRoute (r.engine.parameters, 0, source, targetPitch, 0.02f);
        const auto out = play (r.engine, 144000, { { 0, 0x90, 69, 100 }, { 0, 0xB0, 1, 127 } });
        int rises = 0;
        bool above = true;
        for (size_t at = 24000; at < 120000; at += 480)
        {
            const double offset = cents (measuredFrequency (out.left, 48000.0, at, at + 1920), 440.0);
            if (! above && offset > 4.0)
                ++rises;
            above = above ? offset > -4.0 : offset > 4.0;
        }
        return rises / 2.0;
    };
    const double calm = turnsPerSecond (1.0f, Source::vibratoByWheel);
    const double fast = turnsPerSecond (13.0f, Source::vibratoByWheel);
    check (std::abs (calm - 5.0) <= 0.5 && std::abs (fast - 5.0) <= 0.5, "the wheel's vibrato keeps its own speed whatever LFO 1 does: " + std::to_string (calm) + " and " + std::to_string (fast));
    const double kept = turnsPerSecond (3.0f, Source::lfo1ByWheel);
    check (std::abs (kept - 3.0) <= 0.5, "the wheel can still open LFO 1: " + std::to_string (kept));
}

Take playSong (Engine& e, int samples, const std::vector<MidiEvent>& events, double bpm, double firstBeat = 0.0, int block = 256)
{
    Take whole;
    size_t next = 0;
    for (int at = 0; at < samples; at += block)
    {
        const int n = std::min (block, samples - at);
        std::vector<MidiEvent> now;
        while (next < events.size() && events[next].sample < at + n)
        {
            now.push_back (events[next++]);
            now.back().sample -= at;
        }
        e.setTransport (bpm, firstBeat + double (at) / 48000.0 * bpm / 60.0, true);
        const auto part = play (e, n, now, n);
        whole.left.insert (whole.left.end(), part.left.begin(), part.left.end());
        whole.right.insert (whole.right.end(), part.right.begin(), part.right.end());
    }
    return whole;
}

EqSettings eqWith (std::initializer_list<std::pair<size_t, EqBand>> bands)
{
    EqSettings s = eqSettings ([] (size_t i) { return parameterDescriptions[indexOf (Extra::eq) + i].range.defaultValue; });
    s.on = true;
    for (const auto& [index, band] : bands)
        s.bands[index] = band;
    return s;
}

void testEqCurves()
{
    struct Limit
    {
        double rate;
        double top;
        double most;
    };
    for (const auto& limit : { Limit { 96000.0, 20000.0, 1.0 }, Limit { 48000.0, 5000.0, 1.0 }, Limit { 44100.0, 5000.0, 1.0 } })
    {
        double worst = 0.0;
        for (const auto shape : { EqShape::lowCut, EqShape::lowShelf, EqShape::bell, EqShape::highShelf, EqShape::highCut })
            for (double at = 20.0; at <= limit.top; at *= 1.3)
                for (const double gain : { -24.0, -12.0, -3.0, 3.0, 12.0 })
                    for (const double q : { 0.5, 0.7071, 1.4 })
                    {
                        const auto filter = EqFilter::of (shape, at, gain, q, limit.rate);
                        const EqFilter::Analog analog (shape, gain, q);
                        for (double f = 20.0; f <= 20000.0; f *= 1.2)
                            if (const double wanted = 10.0 * std::log10 (analog.power (f / at)); wanted > -40.0)
                                worst = std::max (worst, std::abs (10.0 * std::log10 (filter.power (f, limit.rate)) - wanted));
                    }
        check (worst < limit.most, "the EQ follows its analog curve at " + std::to_string (int (limit.rate)) + " Hz within " + std::to_string (worst) + " dB up to 20 kHz");
    }

    const auto settings = eqWith ({ { 0, { true, 90.0f, 0.0f, 1.2f, 4 } }, { 1, { true, 200.0f, 5.0f, 0.7071f, 1 } }, { 3, { true, 900.0f, -7.0f, 3.0f, 1 } }, { 6, { true, 9000.0f, 4.0f, 0.7071f, 1 } }, { 7, { true, 15000.0f, 0.0f, 0.7071f, 2 } } });
    double worst = 0.0;
    double leak = 0.0;
    const EqCurve curve (settings, 96000.0);
    for (const double hz : { 60.0, 90.0, 200.0, 900.0, 1000.0, 5000.0, 12000.0, 18000.0 })
    {
        Equalizer eq;
        eq.prepare (96000.0);
        std::vector<float> l (96000);
        std::vector<float> r (96000, 0.0f);
        for (size_t i = 0; i < l.size(); ++i)
            l[i] = 0.25f * float (std::sin (2.0 * M_PI * hz * double (i) / 96000.0));
        const double before = toneLevel (l, hz, 96000.0, 48000, 96000);
        watchAllocations = true;
        eq.process (l.data(), r.data(), int (l.size()), settings);
        watchAllocations = false;
        worst = std::max (worst, std::abs (20.0 * std::log10 (toneLevel (l, hz, 96000.0, 48000, 96000) / before) - curve.decibels (hz)));
        for (const float x : r)
            leak = std::max (leak, double (std::abs (x)));
    }
    check (worst < 0.02, "the curve on screen is the one that is heard, within " + std::to_string (worst) + " dB");
    check (leak == 0.0, "one side never leaks into the other");
}

void testEqMute()
{
    double apart = 0.0;
    bool falls = true;
    for (double knob = -29.7; knob <= 30.0; knob += 0.1)
    {
        apart = std::max (apart, std::abs (eqKnob (eqDecibels (knob)) - knob));
        falls = falls && eqDecibels (knob - 0.1) <= eqDecibels (knob);
    }
    check (apart < 1.0e-6 && falls && eqDecibels (-24.0) == -24.0 && eqDecibels (-30.0) == eqSilence && eqKnob (eqSilence) == -30.0, "a gain knob goes in decibels, and its last step is silence");

    const auto mute = [] (float hz, float q) { return eqWith ({ { 2, { true, hz, -eqReach, q, 1 } } }); };
    double loudest = -200.0;
    double nearby = 0.0;
    for (const double rate : { 44100.0, 96000.0 })
        for (const float hz : { 60.0f, 880.0f, 12000.0f })
            for (const float q : { 1.0f, 12.0f, 40.0f })
            {
                Equalizer eq;
                eq.prepare (rate);
                std::vector<float> l (size_t (3.0 * rate));
                for (size_t i = 0; i < l.size(); ++i)
                    l[i] = 0.5f * float (std::sin (2.0 * M_PI * double (hz) * double (i) / rate));
                auto r = l;
                eq.process (l.data(), r.data(), int (l.size()), mute (hz, q));
                float peak = 0.0f;
                for (size_t i = l.size() * 2 / 3; i < l.size(); ++i)
                    peak = std::max (peak, std::abs (l[i]));
                loudest = std::max (loudest, 20.0 * std::log10 (double (peak) / 0.5 + 1.0e-12));
                if (q > 39.0f)
                    nearby = std::min (nearby, EqCurve (mute (hz, q), rate).decibels (double (hz) * std::pow (2.0, 1.0 / 12.0)));
            }
    check (loudest < -120.0, "a point at the bottom silences its frequency: " + std::to_string (loudest) + " dB");
    check (nearby > -1.0, "and at its narrowest the next note stays: " + std::to_string (nearby) + " dB");
    const EqCurve low (eqWith ({ { 1, { true, 1000.0f, -eqReach, 0.7071f, 1 } } }), 96000.0);
    const EqCurve high (eqWith ({ { 6, { true, 1000.0f, -eqReach, 0.7071f, 1 } } }), 96000.0);
    check (low.decibels (50.0) < -60.0 && low.decibels (8000.0) > -0.5 && high.decibels (18000.0) < -60.0 && high.decibels (100.0) > -0.5, "a shelf at the bottom silences its side and leaves the other");
}

void testEqualizer()
{
    const auto rigFor = [] (const std::vector<std::pair<int, float>>& knobs)
    {
        auto patch = purePatch();
        auto rig = std::make_unique<Rig> (patch);
        for (const auto& [offset, value] : knobs)
            rig->engine.parameters.extra[size_t (Extra::eq) + size_t (offset)] = value;
        return rig;
    };
    watchedAllocations = 0;
    const std::vector<MidiEvent> song { { 0, 0x90, 45, 100 }, { 24000, 0x80, 45, 0 }, { 30000, 0x90, 69, 100 }, { 60000, 0x80, 69, 0 } };
    const auto plain = play (rigFor ({})->engine, 96000, song);
    const auto off = play (rigFor ({ { 2 + 4 * 2 + 2, 12.0f }, { 2, 1.0f }, { 1, 6.0f } })->engine, 96000, song);
    const auto flat = play (rigFor ({ { 0, 1.0f } })->engine, 96000, song);
    check (plain.left == off.left && plain.right == off.right, "with the EQ off the sound is untouched, bit by bit, whatever its bands say");
    check (plain.left == flat.left && plain.right == flat.right, "on and flat it is untouched too");
    {
        auto rig = rigFor ({ { 0, 1.0f }, { 2, 1.0f }, { 3, 2000.0f }, { 4, 3.0f } });
        const auto cut = play (rig->engine, 96000, { { 0, 0x90, 45, 100 }, { 24000, 0x80, 45, 0 } });
        check (toneLevel (cut.left, 110.0, 48000.0, 4800, 20000) < 1.0e-3 * toneLevel (plain.left, 110.0, 48000.0, 4800, 20000), "a low cut clears what is under it, from the first note");
        float first = 0.0f;
        for (size_t i = 0; i < 480; ++i)
            first = std::max (first, std::abs (cut.left[i]));
        float whole = 0.0f;
        for (const float x : plain.left)
            whole = std::max (whole, std::abs (x));
        check (first < 0.05f * whole, "the first note after a rest is already filtered: " + std::to_string (first / whole));
        play (rig->engine, 48000 * 12, {});
        check (rig->engine.isIdle(), "it lets the engine sleep");
    }

    const auto tone = [] (const std::function<EqSettings (int)>& at, int length, int block)
    {
        Equalizer eq;
        eq.prepare (48000.0);
        std::vector<float> l (static_cast<size_t> (length));
        for (size_t i = 0; i < l.size(); ++i)
            l[i] = 0.25f * float (std::sin (2.0 * M_PI * 220.0 * double (i) / 48000.0));
        auto r = l;
        watchAllocations = true;
        for (int i = 0; i < length; i += block)
            eq.process (l.data() + i, r.data() + i, std::min (block, length - i), at (i));
        watchAllocations = false;
        return l;
    };
    const auto still = eqWith ({});
    const auto busy = eqWith ({ { 0, { true, 300.0f, 0.0f, 1.5f, 4 } }, { 2, { true, 220.0f, 9.0f, 1.0f, 1 } }, { 7, { true, 900.0f, 0.0f, 0.7071f, 2 } } });
    auto moved = busy;
    moved.bands[0].frequency = 40.0f;
    moved.bands[0].steps = 1;
    moved.bands[2].frequency = 2500.0f;
    moved.bands[2].gain = -12.0f;
    moved.bands[7].on = false;
    auto muted = busy;
    muted.bands[2].gain = -eqReach;
    muted.bands[1] = { true, 100.0f, -eqReach, 0.7071f, 1 };
    double burst = 0.0;
    for (const float hz : { 60.0f, 220.0f, 1000.0f, 6000.0f })
        for (const auto& [from, to] : { std::pair { 40.0f, 0.3f }, std::pair { 40.0f, 1.0f }, std::pair { 0.3f, 40.0f } })
            for (const float gain : { 12.0f, 30.0f })
                for (const float next : { 1.0f, 0.45f })
                {
                    Equalizer eq;
                    eq.prepare (48000.0);
                    const auto before = eqWith ({ { 2, { true, hz, gain, from, 1 } } });
                    const auto after = eqWith ({ { 2, { true, hz * next, gain, to, 1 } } });
                    float peak = 0.0f;
                    float usual = 0.0f;
                    std::vector<float> l (96);
                    for (int block = 0; block < 5000; ++block)
                    {
                        for (size_t i = 0; i < l.size(); ++i)
                            l[i] = 0.01f * float (std::sin (2.0 * M_PI * double (hz) * double (size_t (block) * l.size() + i) / 48000.0));
                        auto r = l;
                        eq.process (l.data(), r.data(), int (l.size()), block < 2500 ? before : after);
                        for (const float x : l)
                        {
                            peak = std::max (peak, block < 2500 ? 0.0f : std::abs (x));
                            usual = std::max (usual, block > 2300 && (block < 2500 || block > 4800) ? std::abs (x) : 0.0f);
                        }
                    }
                    burst = std::max (burst, 20.0 * std::log10 (double (peak / usual)));
                }
    check (burst < 1.0, "changing the width of a loud band never bursts: " + std::to_string (burst) + " dB over the steady sound");
    auto silent = busy;
    silent.on = false;
    const std::vector<EqSettings> stages { still, busy, muted, moved, silent, busy, still, muted, moved };
    const auto journey = [&stages] (int i) { return stages[size_t (i / 9600) % stages.size()]; };
    const auto jumps = tone (journey, 9600 * 18, 480);
    const float steady = maxSecondDifference (tone ([&busy] (int) { return busy; }, 48000, 480)) + maxSecondDifference (tone ([&still] (int) { return still; }, 48000, 480));
    check (maxSecondDifference (jumps) < 3.0f * steady, "switching it, its bands and its slopes never clicks: " + std::to_string (maxSecondDifference (jumps) / steady));
    const auto other = tone (journey, 9600 * 18, 96);
    float apart = 0.0f;
    for (size_t i = 0; i < jumps.size(); ++i)
        apart = std::max (apart, std::abs (jumps[i] - other[i]));
    check (apart < 1.0e-3f, "the block size of the host does not change it: " + std::to_string (apart));

    {
        Equalizer eq;
        eq.prepare (96000.0);
        uint32_t seed = 7;
        const auto random = [&seed] { seed = seed * 1664525u + 1013904223u; return float (seed >> 8) / 16777216.0f; };
        float most = 0.0f;
        std::vector<float> l (64);
        std::vector<float> r (64);
        for (int block = 0; block < 15000; ++block)
        {
            const auto wild = eqSettings ([&] (size_t i)
            {
                const auto& range = parameterDescriptions[indexOf (Extra::eq) + i].range;
                return i == 0 ? 1.0f : range.minimum + random() * (range.maximum - range.minimum);
            });
            for (size_t i = 0; i < l.size(); ++i)
            {
                l[i] = 0.2f * (random() - 0.5f);
                r[i] = 0.2f * (random() - 0.5f);
            }
            eq.process (l.data(), r.data(), 64, wild);
            for (const float x : l)
                most = std::isfinite (x) ? std::max (most, std::abs (x)) : INFINITY;
        }
        check (most < 200.0f, "with every knob thrown around it stays in control: " + std::to_string (most));

        l.assign (64, std::numeric_limits<float>::quiet_NaN());
        eq.process (l.data(), r.data(), 64, busy);
        for (int i = 0; i < 100; ++i)
        {
            l.assign (64, 0.1f);
            r.assign (64, 0.1f);
            eq.process (l.data(), r.data(), 64, busy);
        }
        check (std::isfinite (l[63]) && std::isfinite (r[63]), "a damaged sample does not stay inside it");
    }
    check (watchedAllocations == 0, "the EQ never allocates");
}

void testHalfTime()
{
    const auto rigFor = [] (float amount, float length)
    {
        auto patch = purePatch();
        patch.reverb.mix = 0.0f;
        auto rig = std::make_unique<Rig> (patch);
        rig->engine.parameters.space = 0.0f;
        setExtra (rig->engine.parameters, Extra::halfTime, amount);
        setExtra (rig->engine.parameters, Extra::halfTimeLength, length);
        return rig;
    };
    const auto rms = [] (const std::vector<float>& x, int from, int to)
    {
        double sum = 0.0;
        for (int i = from; i < to; ++i)
            sum += double (x[size_t (i)]) * double (x[size_t (i)]);
        return std::sqrt (sum / double (to - from));
    };
    watchedAllocations = 0;
    constexpr int beat = 24000;
    {
        auto rig = rigFor (1.0f, 2.0f);
        const auto t = playSong (rig->engine, 4 * beat, { { 0, 0x90, 69, 100 } }, 120.0);
        check (std::abs (cents (measuredFrequency (t.left, 48000.0, beat, 3 * beat), 220.0)) < 1.0, "half-time plays an octave down, in tune");
    }
    {
        const std::vector<MidiEvent> song { { beat, 0x90, 69, 100 }, { beat + 9600, 0x80, 69, 0 }, { 3 * beat, 0x90, 81, 100 }, { 3 * beat + 9600, 0x80, 81, 0 } };
        auto rig = rigFor (1.0f, 2.0f);
        rig->engine.parameters.release = 0.05f;
        const auto t = playSong (rig->engine, 4 * beat, song, 120.0);
        const double loud = rms (t.left, 2 * beat + 1200, 2 * beat + 6000);
        check (rms (t.left, beat, 2 * beat - 200) < 1.0e-3 * loud && loud > 0.01, "what was on beat 2 of the bar is heard on beat 3");
        check (toneLevel (t.left, 440.0, 48000.0, 3 * beat, 4 * beat) < 1.0e-3 * toneLevel (t.left, 220.0, 48000.0, 2 * beat, 3 * beat), "the second half of the bar makes room for the first");
        bool same = true;
        for (const int block : { 64, 1000 })
        {
            auto other = rigFor (1.0f, 2.0f);
            other->engine.parameters.release = 0.05f;
            const auto u = playSong (other->engine, 4 * beat, song, 120.0, 0.0, block);
            for (int i = beat; i < 4 * beat; i += 1200)
                same = same && std::abs (rms (u.left, i, i + 1200) - rms (t.left, i, i + 1200)) < 0.02 * loud;
        }
        check (same, "the block size of the host does not change it");
    }
    {
        auto rig = rigFor (1.0f, 2.0f);
        rig->engine.parameters.release = 0.05f;
        const auto quiet = playSong (rig->engine, 3 * beat, {}, 120.0);
        const auto t = playSong (rig->engine, 2 * beat, { { 0, 0x90, 69, 100 }, { 9600, 0x80, 69, 0 } }, 120.0, 3.0);
        check (rms (quiet.left, 0, 3 * beat) == 0.0 && rms (t.left, 0, beat) < 1.0e-5, "a late note is silent even when the engine was asleep before it");
        const auto rest = playSong (rig->engine, 14 * beat, {}, 120.0, 5.0);
        check (rig->engine.isIdle() && rms (rest.left, 13 * beat, 14 * beat) == 0.0, "it lets the engine sleep once everything has been heard");
    }
    {
        auto rig = rigFor (1.0f, 2.0f);
        play (rig->engine, 37000, {});
        const auto t = play (rig->engine, 2 * beat, { { 0, 0x90, 69, 100 } });
        check (rms (t.left, 1200, 4800) > 0.01 && std::abs (cents (measuredFrequency (t.left, 48000.0, 4800, beat), 220.0)) < 1.0, "with the song stopped it begins with the first note");
    }
    {
        auto rig = rigFor (0.0f, 2.0f);
        auto plain = rigFor (0.0f, 2.0f);
        const auto before = playSong (rig->engine, 2 * beat, { { 0, 0x90, 45, 100 } }, 120.0);
        const auto still = playSong (plain->engine, 2 * beat, { { 0, 0x90, 45, 100 } }, 120.0);
        setExtra (rig->engine.parameters, Extra::halfTime, 1.0f);
        auto turned = playSong (rig->engine, 6 * beat, {}, 120.0, 2.0);
        setExtra (rig->engine.parameters, Extra::halfTimeLength, 0.0f);
        const auto shorter = playSong (rig->engine, 2 * beat, {}, 120.0, 0.0);
        setExtra (rig->engine.parameters, Extra::halfTime, 0.0f);
        const auto after = playSong (rig->engine, beat, {}, 120.0, 2.0);
        for (const auto* part : { &shorter, &after })
            turned.left.insert (turned.left.end(), part->left.begin(), part->left.end());
        const auto steepest = [] (const std::vector<float>& x)
        {
            float most = 0.0f;
            for (size_t i = 1; i < x.size(); ++i)
                most = std::max (most, std::abs (x[i] - x[i - 1]));
            return most;
        };
        const std::vector<float> steady (before.left.begin() + beat, before.left.end());
        check (before.left == still.left && steepest (turned.left) < 2.0f * steepest (steady), "turning it on, its length, a jump in the song and turning it off never click: " + std::to_string (steepest (turned.left) / steepest (steady)));
    }
    for (const int block : { 64, 256, 512 })
    {
        HalfTime tape;
        tape.prepare (48000.0);
        const double step = 140.0 / 60.0 / 48000.0;
        double beatNow = 0.0;
        float worst = 0.0f;
        float last = 0.0f;
        std::vector<float> l (static_cast<size_t> (block));
        std::vector<float> r (static_cast<size_t> (block));
        for (int at = 0; at < 48000 * 14; at += block)
        {
            for (int i = 0; i < block; ++i)
                l[size_t (i)] = r[size_t (i)] = 0.5f * float (std::sin (2.0 * M_PI * 220.0 * double (at + i) / 48000.0));
            tape.process (l.data(), r.data(), block, 1.0f, 2, beatNow, 140.0, true);
            for (const float x : l)
            {
                worst = std::max (worst, std::abs (x - last));
                last = x;
            }
            beatNow += block * step;
            if (beatNow >= 8.0)
                beatNow -= 8.0;
        }
        check (worst < 0.03f, "a looped song never clicks when it starts over, in blocks of " + std::to_string (block) + ": " + std::to_string (worst));
    }
    {
        HalfTime tape;
        tape.prepare (48000.0);
        std::vector<float> l (96000);
        for (size_t i = 0; i < l.size(); ++i)
            l[i] = 0.5f * float (std::sin (2.0 * M_PI * 14000.0 * double (i) / 48000.0));
        auto r = l;
        for (int at = 0; at < 96000; at += 32)
            tape.process (l.data() + at, r.data() + at, 32, 1.0f, 3, double (at) / 24000.0, 120.0, true);
        const double kept = toneLevel (l, 7000.0, 48000.0, 24000, 90000);
        const double ghost = toneLevel (l, 17000.0, 48000.0, 24000, 90000);
        check (kept > 0.12 && ghost < 1.0e-4 * kept, "the slowed sound carries no ghost of its high notes: " + std::to_string (20.0 * std::log10 (ghost / kept)) + " dB");
    }
    check (watchedAllocations.load() == 0, "half-time allocates nothing while it plays");
}

void testMoves()
{
    constexpr int bar = 96000;
    const auto rms = [] (const std::vector<float>& x, int from, int to)
    {
        double sum = 0.0;
        for (int i = from; i < to; ++i)
            sum += double (x[size_t (i)]) * double (x[size_t (i)]);
        return std::sqrt (sum / double (to - from));
    };
    const auto rigFor = [] (const Moves* moves, float space)
    {
        auto patch = purePatch();
        patch.reverb.mix = space;
        auto rig = std::make_unique<Rig> (patch);
        rig->engine.parameters.space = space;
        rig->engine.setMoves (moves);
        return rig;
    };
    const std::vector<MidiEvent> high { { 0, 0x90, 93, 100 } };
    watchedAllocations = 0;
    {
        Moves none;
        Moves later;
        later.set (MoveKind::underwater, { { 4, 8, true } });
        later.set (MoveKind::fullReverb, { { 4, 8, true } });
        Moves off;
        off.set (MoveKind::underwater, { { 0, 8, true } });
        off.setKnob (size_t (Move::underwaterOn), 0.0f);
        const auto plain = playSong (rigFor (nullptr, 0.2f)->engine, bar, high, 120.0);
        check (rms (plain.left, 0, bar) > 0.01 && playSong (rigFor (&none, 0.2f)->engine, bar, high, 120.0).left == plain.left, "a song without sections sounds the same, bit by bit");
        check (playSong (rigFor (&later, 0.2f)->engine, bar, high, 120.0).left == plain.left, "before its bars a section changes nothing, bit by bit");
        check (playSong (rigFor (&off, 0.2f)->engine, bar, high, 120.0).left == plain.left, "turned off, its sections change nothing, bit by bit");
    }
    {
        Moves moves;
        moves.set (MoveKind::underwater, { { 0, 2, true } });
        auto rig = rigFor (&moves, 0.0f);
        auto dry = rigFor (nullptr, 0.0f);
        const auto t = playSong (rig->engine, 3 * bar, high, 120.0);
        const auto u = playSong (dry->engine, 3 * bar, high, 120.0);
        const auto share = [&] (double from, double to) { return rms (t.left, int (from * bar), int (to * bar)) / rms (u.left, int (from * bar), int (to * bar)); };
        check (share (0.05, 0.2) < 0.05 && share (0.5, 0.7) > 2.0 * share (0.05, 0.2) && share (0.5, 0.7) < 0.7 && share (1.7, 1.9) > 0.95, "underwater begins without highs and clears along its bars: " + std::to_string (share (0.05, 0.2)) + ", " + std::to_string (share (0.5, 0.7)) + ", " + std::to_string (share (1.7, 1.9)));
        check (std::equal (t.left.begin() + 2 * bar + 24000, t.left.end(), u.left.begin() + 2 * bar + 24000), "after its bars the sound is the one from before, bit by bit");
        moves.set (MoveKind::underwater, { { 0, 2, false } });
        auto other = rigFor (&moves, 0.0f);
        const auto v = playSong (other->engine, 2 * bar, high, 120.0);
        check (rms (v.left, int (0.05 * bar), int (0.2 * bar)) > 0.9 * rms (u.left, int (0.05 * bar), int (0.2 * bar)) && rms (v.left, int (1.8 * bar), int (1.95 * bar)) < 0.05 * rms (u.left, int (1.8 * bar), int (1.95 * bar)), "the other way it comes in little by little");
        const auto steepest = [] (const std::vector<float>& x, size_t from)
        {
            float most = 0.0f;
            for (size_t i = from; i < x.size(); ++i)
                most = std::max (most, std::abs (x[i] - x[i - 1]));
            return most;
        };
        auto jumping = rigFor (&moves, 0.0f);
        auto whole = playSong (jumping->engine, bar, high, 120.0, 4.0 * 1.9 - 4.0);
        for (const double beat : { 7.8, 0.0, 7.9, 40.0 })
        {
            const auto part = playSong (jumping->engine, 24000, {}, 120.0, beat);
            whole.left.insert (whole.left.end(), part.left.begin(), part.left.end());
        }
        check (steepest (whole.left, 1) < 1.5f * steepest (u.left, 1), "a loop or a jump in the song never clicks");
    }
    {
        const std::vector<MidiEvent> shortNote { { 0, 0x90, 69, 100 }, { 9600, 0x80, 69, 0 } };
        Moves moves;
        moves.set (MoveKind::fullReverb, { { 0, 8, true } });
        auto rig = rigFor (&moves, 0.1f);
        auto dry = rigFor (nullptr, 0.1f);
        rig->engine.parameters.release = dry->engine.parameters.release = 0.05f;
        const auto t = playSong (rig->engine, bar, shortNote, 120.0);
        const auto u = playSong (dry->engine, bar, shortNote, 120.0);
        check (rms (t.left, 48000, bar) > 3.0 * rms (u.left, 48000, bar), "full reverb leaves a much longer tail: " + std::to_string (rms (t.left, 48000, bar) / rms (u.left, 48000, bar)));
        check (rms (t.left, 0, bar) < 2.0 * rms (u.left, 0, bar), "and it does not jump in level");
        const auto after = playSong (rig->engine, 20 * bar, {}, 120.0, 40.0);
        check (rig->engine.isIdle() && rms (after.left, 19 * bar, 20 * bar) == 0.0, "it lets the engine sleep when its bars are over");
    }
    {
        Moves moves;
        moves.set (MoveKind::underwater, { { 0, 8, true } });
        moves.set (MoveKind::fullReverb, { { 0, 8, true } });
        auto stopped = rigFor (&moves, 0.1f);
        auto plain = rigFor (nullptr, 0.1f);
        stopped->engine.setTransport (120.0, 0.0, false);
        plain->engine.setTransport (120.0, 0.0, false);
        check (play (stopped->engine, bar, high).left == play (plain->engine, bar, high).left, "with the song stopped the keys sound as they are");
        moves.beatsPerBar = 3.0;
        moves.set (MoveKind::underwater, { { 2, 3, true } });
        check (moves.amount (MoveKind::underwater, 1.99) <= 0.0f && moves.amount (MoveKind::underwater, 2.0) > 0.79f && moves.amount (MoveKind::underwater, 3.0) <= 0.0f, "a section covers its own bars and no more");
        check (moves.amount (MoveKind::underwater, std::nan ("")) <= 0.0f && moves.amount (MoveKind::underwater, -1.0) <= 0.0f && moves.amount (MoveKind::underwater, 1.0e18) <= 0.0f, "an impossible place in the song asks for nothing");
    }
    for (const auto kind : { MoveKind::underwater, MoveKind::fullReverb })
    {
        const std::string name = kind == MoveKind::underwater ? "underwater" : "full reverb";
        Moves moves;
        moves.set (kind, { { 0, 8, true } });
        {
            auto rig = rigFor (&moves, 0.1f);
            auto dry = rigFor (nullptr, 0.1f);
            for (auto* e : { &rig->engine, &dry->engine })
            {
                e->setTransport (120.0, 0.0, false);
                play (*e, 9600, {});
            }
            const double first = rms (playSong (rig->engine, 480, high, 120.0).left, 0, 480) / rms (playSong (dry->engine, 480, high, 120.0).left, 0, 480);
            check (first < (kind == MoveKind::underwater ? 0.05 : 0.6), name + " is there from the first note of the song: " + std::to_string (first));
        }
        for (const int note : { 45, 57 })
        {
            auto rig = rigFor (&moves, 0.1f);
            auto whole = playSong (rig->engine, 48000, { { 0, 0x90, uint8_t (note), 100 } }, 120.0, 40.0).left;
            for (const double beat : { 0.0, 50.0, 2.0, 30.0, 60.0 })
            {
                const auto part = playSong (rig->engine, 24000, {}, 120.0, beat).left;
                whole.insert (whole.end(), part.begin(), part.end());
            }
            std::array<StateVariableFilter, 2> above;
            for (auto& f : above)
                f.setup (5000.0, 48000.0);
            float tick = 0.0f;
            float loud = 0.0f;
            for (size_t i = 0; i < whole.size(); ++i)
            {
                const float x = above[1].highpass (above[0].highpass (whole[i]));
                if (i > 24000)
                {
                    tick = std::max (tick, std::abs (x));
                    loud = std::max (loud, std::abs (whole[i]));
                }
            }
            const double level = 20.0 * std::log10 (double (tick / loud));
            check (level < -50.0, name + " does not tick when the song jumps under a low note: " + std::to_string (level) + " dB");
        }
        {
            auto rig = rigFor (&moves, 0.0f);
            auto dry = rigFor (nullptr, 0.0f);
            playSong (rig->engine, 48000, high, 120.0);
            playSong (dry->engine, 48000, high, 120.0);
            const auto next = [&] (const std::vector<MidiEvent>& events)
            {
                rig->engine.setTransport (120.0, 2.0, false);
                dry->engine.setTransport (120.0, 2.0, false);
                const auto t = play (rig->engine, 24000, events);
                const auto u = play (dry->engine, 24000, events);
                return rms (t.left, 12000, 24000) / rms (u.left, 12000, 24000);
            };
            const double held = next ({});
            moves.setKnob (2 * size_t (kind), 0.0f);
            const double off = next ({});
            moves.setKnob (2 * size_t (kind), 1.0f);
            const double on = next ({});
            moves.set (kind, {});
            const double gone = next ({});
            moves.set (kind, { { 0, 8, true } });
            check (held < 0.9 && on < 0.9 && std::abs (off - 1.0) < 0.01 && std::abs (gone - 1.0) < 0.01, name + " stays on a note that was ringing when the song stopped, until it is turned off or its section goes");
            const double fresh = next ({ { 0, 0x90, 95, 100 } });
            check (std::abs (fresh - 1.0) < 0.01, name + " lets go when a key is played with the song stopped");
        }
        for (const bool enters : { true, false })
        {
            Moves later;
            later.set (kind, { enters ? MoveSection { 1, 8, true } : MoveSection { 0, 1, false } });
            for (const int block : { 480, 2048 })
            {
                auto rig = rigFor (&later, 0.1f);
                auto dry = rigFor (nullptr, 0.1f);
                const std::vector<MidiEvent> onTheBar { { bar, 0x90, 93, 100 } };
                const auto t = playSong (rig->engine, 2 * bar, onTheBar, 120.0, 0.0, block).left;
                const auto u = playSong (dry->engine, 2 * bar, onTheBar, 120.0, 0.0, block).left;
                if (enters)
                    check (rms (t, bar, bar + 480) < (kind == MoveKind::underwater ? 0.05 : 0.6) * rms (u, bar, bar + 480), name + " is whole on the first note after a silence, in blocks of " + std::to_string (block));
                else
                    check (t == u && rms (u, bar, bar + 480) > 0.0, name + " leaves nothing on a note after its bars, bit by bit, in blocks of " + std::to_string (block));
            }
        }
        {
            auto rig = rigFor (&moves, 0.0f);
            auto dry = rigFor (nullptr, 0.0f);
            std::vector<float> voice (256);
            for (size_t i = 0; i < voice.size(); ++i)
                voice[i] = 0.1f * float (std::sin (2.0 * M_PI * 3000.0 * double (i) / 48000.0));
            const auto sung = [&] (Engine& e, int blocks, bool rolling)
            {
                Take t;
                for (int i = 0; i < blocks; ++i)
                {
                    e.setTransport (120.0, 1.0, rolling);
                    e.setInsert (voice.data(), voice.data());
                    t = play (e, 256, {});
                }
                return rms (t.left, 0, 256);
            };
            sung (rig->engine, 100, true);
            const double plain = sung (dry->engine, 300, false);
            const double ringing = sung (rig->engine, 100, false);
            rig->engine.keyPlayed();
            const double played = sung (rig->engine, 200, false);
            check (ringing < 0.9 * plain && std::abs (played / plain - 1.0) < 0.01, name + " lets go of a voice too when a key is played with the song stopped");
        }
        moves.setKnob (2 * size_t (kind) + 1, std::nanf (""));
        check (std::isfinite (moves.amount (kind, 1.0)), name + " never takes a depth that is not a number");
    }
    {
        const auto lane = tidy ({ { 10, 20, true }, { -4, 6, false }, { 15, 30, false }, { 8, 8, true }, { 1020, 4000, true }, { 9, 3, true } });
        check (lane == MoveLane { { 0, 6, false }, { 10, 20, true }, { 20, 30, false }, { 1020, 1024, true } }, "damaged sections are put in order without touching each other");
        check (tidy (MoveLane (100, MoveSection { 0, 1, true })).size() == 1, "a section on top of another does not stay");
    }
    check (watchedAllocations.load() == 0, "the moves allocate nothing while they play");
}

void testEveryRouteIsSafe()
{
    watchedAllocations = 0;
    float worst = 0.0f;
    bool finite = true;
    for (size_t target = 1; target < modulationTargets.size(); ++target)
    {
        auto patch = purePatch();
        patch.pad.gainDb = -12.0f;
        patch.halo.gainDb = -12.0f;
        patch.fm1.index = 2.0f;
        Rig rig (patch);
        setEveryEffect (rig.engine.parameters);
        setExtra (rig.engine.parameters, Extra::filterMode, float (1 + target % 3));
        setExtra (rig.engine.parameters, Extra::filterReso, 0.8f);
        setExtra (rig.engine.parameters, Extra::lfo1Rate, 13.0f);
        setExtra (rig.engine.parameters, Extra::lfo1Shape, float (target % 6));
        setExtra (rig.engine.parameters, Extra::macro1, 1.0f);
        for (int i = 0; i < routeCount; ++i)
            setRoute (rig.engine.parameters, i, Source (1 + (int (target) + i) % (int (Source::count) - 1)), i < 6 ? target : 1 + (target + size_t (i)) % (modulationTargets.size() - 1), i % 2 == 0 ? 1.0f : -1.0f);
        const auto t = play (rig.engine, 24000, { { 0, 0xB0, 1, 127 }, { 0, 0xD0, 100, 0 }, { 0, 0x90, 40, 110 }, { 6000, 0x90, 67, 90 }, { 12000, 0x80, 40, 0 } });
        for (size_t i = 0; i < t.left.size(); ++i)
        {
            finite = finite && std::isfinite (t.left[i]) && std::isfinite (t.right[i]);
            worst = std::max ({ worst, std::abs (t.left[i]), std::abs (t.right[i]) });
        }
    }
    check (finite && worst <= 0.9f, "every target driven to its limits stays finite and under full scale, peak " + std::to_string (worst));
    check (watchedAllocations.load() == 0, "modulation does not allocate on the audio thread");
}

void testDrawnWave()
{
    for (int shape = 0; shape < Drawing::shapes; ++shape)
    {
        const auto drawing = Drawing::of (shape);
        float worst = 0.0f;
        for (int i = 0; i < 1000; ++i)
            worst = std::max (worst, std::abs (drawing.valueAt (float (i) / 1000.0f) - lfoValue (shape, double (i) / 1000.0, 1u)));
        check (drawing.isValid() && worst < 0.02f, "shape " + std::to_string (shape) + " starts a drawing that matches it (" + std::to_string (worst) + ")");
    }
    const Drawing cut { 0, { { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.0f }, { 0.5f, -1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f } } };
    const float nan = std::nanf ("");
    check (cut.isValid() && ! Drawing { 0, { { 0.0f, 0.0f, 0.0f } } }.isValid() && ! Drawing { 4, cut.points }.isValid() && ! Drawing { 0, { { 0.0f, nan, 0.0f }, { 1.0f, 0.0f, 0.0f } } }.isValid()
               && ! Drawing { 0, { { 0.0f, 0.0f, 0.0f }, { 0.7f, 0.0f, 0.0f }, { 0.3f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } } }.isValid() && ! Drawing { 0, { { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.5f, 0.0f } } }.isValid(),
           "damaged drawings are refused");
    DrawnWave wave;
    check (! wave.replaces (0), "without a drawing the fixed shape plays");
    wave.set (cut);
    check (wave.replaces (0) && ! wave.replaces (1), "a drawing belongs to the shape it was made from");
    float last = wave.read (0.0, 0.005);
    float jump = 0.0f;
    for (int i = 1; i < 3000; ++i)
    {
        const float now = wave.read (double (i) * 32.0 / 48000.0, 0.005);
        jump = std::max (jump, std::abs (now - last));
        last = now;
    }
    check (wave.read (0.0, 0.005) == 1.0f && jump < 0.6f && wave.read (0.45, 0.005) == 1.0f && wave.read (0.55, 0.005) == -1.0f, "a vertical line is crossed in several steps (" + std::to_string (jump) + ")");
    wave.set ({});
    check (! wave.replaces (0), "clearing it brings the shape back");

    const auto level = [] (const Drawing& drawing, int shape)
    {
        auto patch = purePatch();
        patch.pad.gainDb = -6.0f;
        patch.pad.attack = 0.01f;
        Rig rig (patch);
        rig.engine.waves[0].set (drawing);
        setExtra (rig.engine.parameters, Extra::lfo1Shape, float (shape));
        setExtra (rig.engine.parameters, Extra::lfo1Rate, 5.0f);
        setRoute (rig.engine.parameters, 3, Source::lfo1, targetLevel, 0.5f);
        const auto sound = play (rig.engine, 48000, { { 0, 0x90, 45, 100 } }).left;
        return rms (sound, 19200, 48000);
    };
    const Drawing high { 0, { { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f } } };
    const Drawing low { 0, { { 0.0f, -1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f } } };
    const float ratio = level (high, 0) / level (low, 0);
    check (ratio > 2.7f && ratio < 3.3f, "the drawn wave is what moves the sound (" + std::to_string (ratio) + ")");
    check (level (high, 1) == level ({}, 1), "another shape plays as it always did");
}

void testInstantAttack()
{
    ModEnvelope instant;
    instant.start();
    check (instant.advance (1.0 / 48000.0, 0.001f, 1.0f, 1.0f, 0.1f) == 1.0f, "an attack at the bottom of its range is full from the first sample");
    ModEnvelope slow;
    slow.start();
    float level = 0.0f;
    for (int i = 0; i < 48; ++i)
        level = slow.advance (1.0 / 48000.0, 0.002f, 1.0f, 1.0f, 0.1f);
    check (std::abs (level - 0.5f) < 0.001f, "a 2 ms attack is halfway after 1 ms");
}

void testModulationIsAudibleAndSmooth()
{
    const auto run = [] (size_t target, float amount, int filter)
    {
        auto patch = purePatch();
        patch.pad.gainDb = -6.0f;
        patch.pad.attack = 0.01f;
        patch.pad.cutoffHz = 12000.0f;
        Rig rig (patch);
        setExtra (rig.engine.parameters, Extra::filterMode, float (filter));
        setExtra (rig.engine.parameters, Extra::filterCutoff, 700.0f);
        setExtra (rig.engine.parameters, Extra::lfo1Rate, 3.0f);
        setRoute (rig.engine.parameters, 3, Source::lfo1, target, amount);
        return play (rig.engine, 72000, { { 0, 0x90, 45, 100 } }).left;
    };
    const auto swing = [] (const std::vector<float>& x)
    {
        float low = 1.0e9f;
        float high = 0.0f;
        for (size_t at = 24000; at + 2400 <= 72000; at += 2400)
        {
            const float level = rms (x, at, at + 2400);
            low = std::min (low, level);
            high = std::max (high, level);
        }
        return high / low;
    };
    check (swing (run (targetLevel, 0.8f, 0)) > 3.0f, "an LFO on Level is a tremolo");
    check (swing (run (21, 0.5f, 1)) > 1.6f, "an LFO on the filter opens and closes the sound");
    const auto still = run (targetLevel, 0.0f, 0);
    const auto moving = run (targetLevel, 0.8f, 0);
    float a = 0.0f;
    float b = 0.0f;
    for (size_t i = 24001; i < still.size(); ++i)
    {
        a = std::max (a, std::abs (still[i] - still[i - 1]));
        b = std::max (b, std::abs (moving[i] - moving[i - 1]));
    }
    check (b < 2.2f * a, "level modulation moves without steps");
}

void testHumanVariesRepeatedNotes()
{
    const auto difference = [] (float human)
    {
        auto f = sineFixture (60, 261.63, 48000.0, 2.0);
        auto second = sineFixture (63, 311.13, 48000.0, 2.0, 1.1, 0.4f);
        f->set.zones[0].highNote = 61;
        second->set.zones[0].lowNote = 62;
        f->set.zones.push_back (std::move (second->set.zones[0]));
        Engine e;
        e.prepare (48000.0);
        e.publishProgram (&f->program);
        waitForProgram (e, 48000.0);
        setExtra (e.parameters, Extra::human, human);
        e.parameters.release = 0.05f;
        const auto t = play (e, 96000, { { 0, 0x90, 60, 90 }, { 9600, 0x80, 60, 0 }, { 48000, 0x90, 60, 90 }, { 57600, 0x80, 60, 0 } });
        double sum = 0.0;
        for (size_t i = 0; i < 9600; ++i)
            sum += std::abs (t.left[i] - t.left[48000 + i]);
        return sum / 9600.0;
    };
    check (difference (0.0f) < 1.0e-6, "without Human a repeated note is identical");
    check (difference (1.0f) > 1.0e-3, "Human makes a repeated note a different take");
}

void testLayersAndStudio()
{
    auto patch = purePatch();
    Rig muted (patch);
    setExtra (muted.engine.parameters, Extra::layerFm, layerOffDb);
    check (rms (play (muted.engine, 24000, { { 0, 0x90, 60, 100 } }).left, 0, 24000) < 1.0e-6f, "a layer at its minimum is silent");

    auto model = sineFixture (69, 440.0 * 1.5, 48000.0, 1.0);
    auto& zone = model->set.zones[0];
    zone.loopStart = 4800;
    zone.loopEnd = 4800 + 4800 * 8;
    model->set.attack = 0.01;
    model->set.release = 0.2;
    Rig rig (patch);
    rig.program.studio = &model->set;
    setExtra (rig.engine.parameters, Extra::studio, 1.0f);
    const auto t = play (rig.engine, 48000 * 5, { { 0, 0x90, 69, 100 }, { 48000 * 4, 0x80, 69, 0 } });
    check (toneLevel (t.left, 660.0, 48000.0, 48000 * 3, 48000 * 4 - 4800) > 30.0 * toneLevel (t.left, 440.0, 48000.0, 48000 * 3, 48000 * 4 - 4800), "Studio at full replaces the original and its loop holds past the recording");
    float jump = 0.0f;
    for (size_t i = 24000; i < 48000 * 3; ++i)
        jump = std::max (jump, std::abs (t.left[i] - t.left[i - 1]));
    check (jump < 1.3f * 2.0f * float (M_PI) * 660.0f / 48000.0f * 1.4143f * rms (t.left, 48000, 96000), "the loop has no click");
    check (rms (t.left, 48000 * 5 - 2400, 48000 * 5) < 1.0e-4f, "the studio layer ends after release");
}

void testSpaceMatchesDirectConvolution()
{
    constexpr int length = 30000;
    std::vector<float> impulse (length);
    Noise noise;
    for (int i = 0; i < length; ++i)
        impulse[size_t (i)] = noise.next() * float (std::exp (-double (i) / 6000.0));
    const SpaceKernel kernel (impulse.data(), impulse.data(), length);
    Convolver c;
    c.allocate();
    std::vector<float> left (48000, 0.0f);
    left[0] = 1.0f;
    left[7777] = -0.5f;
    auto right = left;
    for (int at = 0, turn = 0; at < 48000; ++turn)
    {
        const int n = std::min (turn % 2 == 0 ? 32 : 19, 48000 - at);
        c.process (left.data() + at, right.data() + at, n, kernel, 1.0f);
        at += n;
    }
    float error = 0.0f;
    for (int i = 9000; i < 48000; ++i)
    {
        const int first = i - Convolver::latency;
        const int second = first - 7777;
        const float expected = (first < length ? impulse[size_t (first)] : 0.0f) - (second < length ? 0.5f * impulse[size_t (second)] : 0.0f);
        error = std::max (error, std::abs (left[size_t (i)] - expected));
    }
    check (error < 1.0e-4f, "the convolution matches the direct sum, error " + std::to_string (error));
    std::vector<float> silence (256, 0.0f);
    std::vector<float> other (256, 0.0f);
    for (int i = 0; i < 400 && ! c.isIdle(); ++i)
    {
        std::fill (silence.begin(), silence.end(), 0.0f);
        std::fill (other.begin(), other.end(), 0.0f);
        c.process (silence.data(), other.data(), 256, kernel, 1.0f);
    }
    check (c.isIdle(), "the space goes idle once its tail is over");
}

void testSpaceSwitchesWithoutClicks()
{
    std::vector<float> impulse (24000);
    Noise noise;
    for (size_t i = 0; i < impulse.size(); ++i)
        impulse[i] = 0.02f * noise.next() * float (std::exp (-double (i) / 5000.0));
    const SpaceKernel first (impulse.data(), impulse.data(), 24000);
    const SpaceKernel second (impulse.data(), impulse.data(), 9000);
    auto patch = purePatch();
    patch.reverb.mix = 0.5f;
    Rig rig (patch);
    rig.engine.setSpace (nullptr);
    check (! rig.engine.holdsSpaceMemory(), "a sound without a space takes no memory for one");
    rig.engine.setSpace (&first);
    rig.engine.setSpace (nullptr);
    check (rig.engine.holdsSpaceMemory(), "the first space takes it before the audio thread needs it");
    watchedAllocations = 0;
    const auto steepest = [&rig] (const SpaceKernel* kernel, const std::vector<MidiEvent>& events)
    {
        rig.engine.setSpace (kernel);
        const auto t = play (rig.engine, 24000, events);
        float jump = 0.0f;
        for (size_t i = 2400; i < t.left.size(); ++i)
            jump = std::max (jump, std::abs (t.left[i] - t.left[i - 1]));
        return jump;
    };
    const float calm = steepest (nullptr, { { 0, 0x90, 57, 100 } });
    const float a = steepest (&first, {});
    const float b = steepest (&second, {});
    const float c = steepest (nullptr, {});
    check (std::max ({ a, b, c }) < 1.6f * calm, "changing space while a note rings does not click");
    check (rig.engine.spaceInUse() == nullptr && watchedAllocations.load() == 0, "an old space is let go and nothing is allocated");
}

/** A voice made of pulses through two resonances. The melody gives a MIDI pitch for every moment, or a negative number for silence. */
std::vector<float> sung (double seconds, double rate, const std::function<double (double)>& melody, double formant = 800.0, double evenOnly = 0.0)
{
    std::vector<float> out (size_t (seconds * rate), 0.0f);
    double phase = 0.0;
    double level = 0.0;
    std::array<std::array<double, 2>, 2> state {};
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double midi = melody (double (i) / rate);
        const double hz = midi < 0.0 ? 0.0 : 440.0 * std::exp2 ((midi - 69.0) / 12.0);
        level += ((midi < 0.0 ? 0.0 : 1.0) - level) * 0.004;
        const double step = hz / rate;
        phase += step;
        double pulse = 0.0;
        if (phase >= 1.0)
        {
            phase -= 1.0;
            pulse = 1.0;
        }
        else if (evenOnly > 0.0 && phase >= 0.5 && phase - step < 0.5)
            pulse = evenOnly;
        double sum = 0.0;
        for (size_t k = 0; k < 2; ++k)
        {
            const double centre = k == 0 ? formant : 2.6 * formant;
            const double r = std::exp (-M_PI * (k == 0 ? 90.0 : 160.0) / rate);
            const double y = pulse + 2.0 * r * std::cos (2.0 * M_PI * centre / rate) * state[k][0] - r * r * state[k][1];
            state[k] = { y, state[k][0] };
            sum += (k == 0 ? 1.0 : 0.35) * y;
        }
        out[i] = float (0.05 * level * sum);
    }
    return out;
}

double pitchOf (const std::vector<float>& x, size_t from, size_t count, double rate)
{
    double best = 0.0;
    double top = -1.0;
    const auto like = [&] (int lag)
    {
        double cross = 0.0;
        double a = 1.0e-12;
        double b = 1.0e-12;
        for (size_t i = from; i < from + count; ++i)
        {
            cross += double (x[i]) * double (x[i + size_t (lag)]);
            a += double (x[i]) * double (x[i]);
            b += double (x[i + size_t (lag)]) * double (x[i + size_t (lag)]);
        }
        return cross / std::sqrt (a * b);
    };
    for (int lag = int (rate / 1200.0); lag < int (rate / 55.0); ++lag)
        if (const double score = like (lag); score > top + 0.02)
        {
            top = score;
            best = lag;
        }
    const double a = like (int (best) - 1);
    const double b = like (int (best));
    const double c = like (int (best) + 1);
    return 69.0 + 12.0 * std::log2 (rate / (best + 0.5 * (a - c) / (a - 2.0 * b + c)) / 440.0);
}

double bandEnergy (const std::vector<float>& x, size_t from, size_t count, double low, double high, double rate)
{
    double sum = 0.0;
    for (double hz = low; hz < high; hz += 12.0)
    {
        double re = 0.0;
        double im = 0.0;
        for (size_t i = 0; i < count; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * double (i) / double (count));
            re += w * double (x[from + i]) * std::cos (2.0 * M_PI * hz * double (i) / rate);
            im += w * double (x[from + i]) * std::sin (2.0 * M_PI * hz * double (i) / rate);
        }
        sum += re * re + im * im;
    }
    return sum;
}

Take playVocal (VocalPlayer& p, double seconds, const std::vector<MidiEvent>& events, int block = 128)
{
    Take take;
    size_t next = 0;
    std::vector<float> l (size_t (block), 0.0f);
    std::vector<float> r (size_t (block), 0.0f);
    std::vector<MidiEvent> now;
    now.reserve (64);
    for (int at = 0; at < int (seconds * 48000.0); at += block)
    {
        now.clear();
        while (next < events.size() && events[next].sample < at + block)
        {
            now.push_back (events[next++]);
            now.back().sample -= at;
        }
        p.process (l.data(), r.data(), block, now.data(), int (now.size()));
        take.left.insert (take.left.end(), l.begin(), l.end());
        take.right.insert (take.right.end(), r.begin(), r.end());
    }
    return take;
}

MidiEvent press (double seconds, int note) { return { int (seconds * 48000.0), 0x90, uint8_t (note), 100 }; }
MidiEvent lift (double seconds, int note) { return { int (seconds * 48000.0), 0x80, uint8_t (note), 0 }; }

void testVocalPitchAndFormant()
{
    for (const double rate : { 44100.0, 48000.0 })
        for (const int root : { 48, 64 })
        {
            const auto kit = analyseVocal (sung (1.5, rate, [root] (double) { return double (root); }), rate, {}, "tone");
            const bool one = kit->slices.size() == 1;
            check (one && std::abs (kit->slices[0].root - float (root)) < 0.05f && kit->slices[0].loopEnd > kit->slices[0].loopStart, "a held note is one cut with its pitch, " + std::to_string (root) + " at " + std::to_string (int (rate)));
            if (! one)
                continue;
            double worst = 0.0;
            for (const int note : { root - 12, root - 5, root, root + 7, root + 12 })
                for (const float formant : { -7.0f, 0.0f, 7.0f })
                {
                    VocalPlayer p;
                    p.prepare (48000.0);
                    p.setKit (kit.get());
                    p.set (Vocal::formant, formant);
                    const auto take = playVocal (p, 1.0, { press (0.0, note) });
                    worst = std::max (worst, std::abs (pitchOf (take.left, 14400, 9600, 48000.0) - double (note)));
                }
            check (worst < 0.06, "a voice sings the key within 6 cents at every formant, worst " + std::to_string (100.0 * worst));
        }
    const auto kit = analyseVocal (sung (1.5, 48000.0, [] (double) { return 50.0; }), 48000.0, {}, "tone");
    std::array<double, 3> lean {};
    for (size_t i = 0; i < 3; ++i)
    {
        VocalPlayer p;
        p.prepare (48000.0);
        p.setKit (kit.get());
        p.set (Vocal::formant, float (i) * 7.0f - 7.0f);
        const auto take = playVocal (p, 0.8, { press (0.0, 50) });
        lean[i] = bandEnergy (take.left, 14400, 9600, 950.0, 1400.0, 48000.0) / bandEnergy (take.left, 14400, 9600, 400.0, 680.0, 48000.0);
    }
    check (lean[0] < 0.4 * lean[1] && lean[1] < 0.4 * lean[2], "the formant knob moves the colour of the voice and not its note");
}

void testVocalOctave()
{
    const auto kit = analyseVocal (sung (1.2, 44100.0, [] (double) { return 53.0; }, 800.0, 0.8), 44100.0, {}, "tone");
    check (kit->slices.size() == 1 && std::abs (kit->slices[0].root - 53.0f) < 0.1f, "strong even harmonics do not raise the note an octave");
}

void testVocalCuts()
{
    const double rate = 44100.0;
    const auto count = [&] (const std::function<double (double)>& melody, VocalCutting cutting = VocalCutting::notes)
    { return analyseVocal (sung (3.0, rate, melody), rate, {}, "line", cutting)->slices; };
    const auto rests = count ([] (double t) { return std::fmod (t, 1.0) < 0.7 ? 60.0 + 2.0 * std::floor (t) : -1.0; });
    check (rests.size() == 3 && std::abs (rests[1].root - 62.0f) < 0.1f, "silences separate the cuts: " + std::to_string (rests.size()));
    const auto legato = [] (double t) { return t < 1.0 ? 60.0 : t < 2.0 ? 64.0 : 62.0; };
    const auto tied = count (legato);
    bool apart = tied.size() == 3;
    for (size_t i = 1; i < tied.size(); ++i)
        apart = apart && tied[i - 1].end <= tied[i].start && std::abs (double (tied[i].start) / rate - double (i)) < 0.06;
    check (apart, "tied notes are cut where the melody moves, without overlapping");
    check (count ([] (double t) { return 60.0 + 0.8 * std::sin (2.0 * M_PI * 5.8 * t); }).size() == 1, "vibrato stays in one cut");
    const auto line = count (legato, VocalCutting::phrases);
    check (line.size() == 1 && line[0].melody && std::abs (line[0].root - 60.0f) < 0.1f, "a phrase is one cut that plays as sung on C5");
    check (analyseVocal (std::vector<float> (44100, 0.0f), rate, {}, "")->slices.empty() && analyseVocal ({}, rate, {}, "")->slices.empty()
               && analyseVocal (std::vector<float> (44100, std::nanf ("")), rate, {}, "")->slices.empty(),
           "silence, nothing and damaged audio give no cuts");
}

void testVocalPlaying()
{
    const auto kit = analyseVocal (sung (3.0, 44100.0, [] (double t) { return std::fmod (t, 1.0) < 0.8 ? 57.0 + 3.0 * std::floor (t) : -1.0; }), 44100.0, {}, "three");
    check (kit->slices.size() == 3, "the test voice has three cuts");
    VocalPlayer p;
    p.prepare (48000.0);
    p.setKit (kit.get());
    const auto held = playVocal (p, 5.0, { press (0.0, 60), lift (4.0, 60) });
    double late = 0.0;
    for (size_t i = 3 * 48000; i < 4 * 48000; ++i)
        late = std::max (late, std::abs (double (held.left[i])));
    check (late > 0.05 && p.isIdle(), "a held key keeps singing past the end of its cut and rests after letting go");
    double jump = 0.0;
    double inside = 0.0;
    for (size_t i = 2; i < held.left.size(); ++i)
        (i > 4 * 48000 ? jump : inside) = std::max (i > 4 * 48000 ? jump : inside, std::abs (double (held.left[i]) - 2.0 * double (held.left[i - 1]) + double (held.left[i - 2])));
    check (jump <= inside, "letting go does not click");

    p.set (Vocal::mode, 1.0f);
    const auto second = playVocal (p, 0.8, { press (0.0, 61) });
    check (std::abs (pitchOf (second.left, 9600, 9600, 48000.0) - 60.0) < 0.06, "in slices the second key plays the second cut at its own note");
    p.releaseAll();
    playVocal (p, 0.2, {});
    p.set (Vocal::scale, 1.0f);
    p.set (Vocal::key, 1.0f);
    const auto keyed = playVocal (p, 0.8, { press (0.0, 60) });
    const double moved = pitchOf (keyed.left, 9600, 9600, 48000.0);
    check (std::abs (moved - 56.0) < 0.06 || std::abs (moved - 58.0) < 0.06, "with a key chosen a cut moves to a note of that key");
    p.releaseAll();
    playVocal (p, 0.2, {});
    const auto nothing = playVocal (p, 0.2, { press (0.0, 90) }).left;
    check (std::all_of (nothing.begin(), nothing.end(), [] (float x) { return std::abs (x) < 1.0e-4f; }), "a key without a cut is silent");
    p.audition (2);
    check (p.isWaiting() && std::abs (pitchOf (playVocal (p, 0.6, {}).left, 9600, 9600, 48000.0) - 63.0) < 0.06 && ! p.isWaiting(), "clicking a cut plays it as it was sung");
}

void testSpokenPhrases()
{
    const double rate = 48000.0;
    const auto talk = sung (6.0, rate, [] (double t) { return std::fmod (t, 2.0) < 1.6 ? 62.0 + 4.0 * std::sin (3.0 * t) : -1.0; });
    auto kit = analyseVocal (talk, rate, { { 0, 81600, "one" }, { 96000, 177600, "two" }, { 192000, 273600, "three" } }, "talk");
    leaveSpoken (*kit);
    check (kit->slices.size() == 3 && std::all_of (kit->slices.begin(), kit->slices.end(), [] (const VocalSlice& s) { return s.root < 0.0f && ! s.melody && s.loopEnd == 0; }), "speech has no notes and no loops");
    VocalPlayer p;
    p.prepare (rate);
    p.setKit (kit.get());
    p.set (Vocal::mode, 1.0f);
    p.set (Vocal::whole, 1.0f);
    const auto exact = [&] (const Take& take, size_t from, size_t count, int start)
    {
        double cross = 0.0;
        double a = 1.0e-12;
        double b = 1.0e-12;
        for (size_t i = from; i < from + count; ++i)
        {
            const double x = double (talk[size_t (start) + i]) - double (talk[size_t (start) + i - 2]);
            const double y = double (take.left[i]) - double (take.left[i - 2]);
            cross += x * y;
            a += x * x;
            b += y * y;
        }
        return cross / std::sqrt (a * b);
    };
    const auto first = playVocal (p, 2.0, { press (0.0, 61), lift (0.1, 61) });
    const double match = exact (first, 4800, 60000, 96000);
    playVocal (p, 0.2, { { 0, 0xE0, 0, 100 } });
    const double centred = exact (playVocal (p, 2.0, { { 0, 0xE0, 0, 64 }, press (0.0, 61), lift (0.1, 61) }), 4800, 60000, 96000);
    check (centred > 0.975, "the wheel back at its centre right before a phrase leaves it as recorded, " + std::to_string (centred));
    p.set (Vocal::formant, 0.01f);
    const double rebuilt = exact (playVocal (p, 2.0, { press (0.0, 61), lift (0.1, 61) }), 4800, 60000, 96000);
    p.set (Vocal::formant, 0.0f);
    check (match > 0.975 && rebuilt < 0.9 && p.isIdle(), "a phrase plays as it was recorded to its end after the key is lifted, " + std::to_string (match) + ", rebuilt pulse by pulse " + std::to_string (rebuilt));

    const auto bend = [] (const std::vector<float>& x, size_t from, size_t to)
    {
        double most = 0.0;
        for (size_t i = std::max<size_t> (2, from); i < to; ++i)
            most = std::max (most, std::abs (double (x[i]) - 2.0 * double (x[i - 1]) + double (x[i - 2])));
        return most;
    };
    Take moved;
    p.audition (0);
    const auto before = playVocal (p, 0.5, {});
    p.set (Vocal::formant, 3.0f);
    const auto after = playVocal (p, 0.5, {});
    moved.left = before.left;
    moved.left.insert (moved.left.end(), after.left.begin(), after.left.end());
    const double seam = bend (moved.left, 23900, 24600);
    const double usual = std::max (bend (moved.left, 4800, 23900), bend (moved.left, 24600, 48000));
    check (seam < 1.5 * usual && bandEnergy (moved.left, 26400, 9600, 60.0, 400.0, rate) > 0.0, "turning a knob in the middle of a phrase does not click, " + std::to_string (seam / usual));
    p.set (Vocal::formant, 0.0f);
    p.releaseAll();
    playVocal (p, 0.2, {});

    bool whole = true;
    for (const double bpm : { 90.0, 122.0, 140.0 })
        for (const double seconds : { 0.4, 1.7, 3.1, 7.3 })
        {
            const double beats = seconds / paceToFit (seconds, bpm) * bpm / 60.0;
            whole = whole && std::abs (beats - std::round (beats)) < 1.0e-6 && (beats < 1.5 || std::abs (std::fmod (beats, 2.0)) < 1.0e-6);
        }
    check (whole, "Fit to tempo gives every phrase whole half bars");
    p.set (Vocal::fit, 1.0f);
    p.setTransport (100.0, 0.0, false);
    const auto fitted = playVocal (p, 4.0, { press (0.0, 60), lift (0.1, 60) });
    size_t last = 0;
    for (size_t i = 0; i < fitted.left.size(); ++i)
        if (std::abs (fitted.left[i]) > 0.003f)
            last = i;
    const double talked = double (last) / rate;
    const double expected = 1.6 / paceToFit (1.7, 100.0);
    check (std::abs (talked - expected) < 0.06, "a fitted phrase really lasts that long: " + std::to_string (talked) + " s, expected " + std::to_string (expected));
}

void testChopPatterns()
{
    const auto kit = analyseVocal (sung (6.0, 44100.0, [] (double t) { return std::fmod (t, 1.0) < 0.8 ? 57.0 + 2.0 * std::floor (t) : -1.0; }), 44100.0, {}, "six");
    bool same = true;
    bool inKey = true;
    bool ordered = true;
    int different = 0;
    const auto alike = [] (const ChopPattern& a, const ChopPattern& b)
    {
        bool equal = a.count == b.count;
        for (int i = 0; i < a.count && equal; ++i)
            equal = a.steps[size_t (i)].start == b.steps[size_t (i)].start && a.steps[size_t (i)].slice == b.steps[size_t (i)].slice && a.steps[size_t (i)].note == b.steps[size_t (i)].note;
        return equal;
    };
    ChopPattern before;
    for (int seed = 0; seed < 200; ++seed)
    {
        const int key = seed % 12;
        const int scale = seed % 2;
        const auto made = makeChop (*kit, 0, seed, float (seed % 11) / 10.0f, key, scale);
        same = same && alike (made, makeChop (*kit, 0, seed, float (seed % 11) / 10.0f, key, scale));
        different += alike (made, before) ? 0 : 1;
        before = made;
        int last = -1;
        for (int i = 0; i < made.count; ++i)
        {
            const auto& s = made.steps[size_t (i)];
            ordered = ordered && s.start > last && s.start < chopSteps && s.length > 0.0f && float (s.start) + s.length <= float (chopSteps) && s.slice >= 0 && s.slice < int (kit->slices.size());
            last = s.start;
            inKey = inKey && nearestInKey (s.note, key, scale) == s.note;
        }
        ordered = ordered && made.count >= 4;
    }
    check (same && different > 195, "a chop number always gives the same chop, and another number another one");
    check (inKey && ordered, "chops stay in key and inside their two bars");

    std::array<int, 2> onset {};
    for (size_t i = 0; i < 2; ++i)
    {
        VocalPlayer p;
        p.prepare (48000.0);
        p.setKit (kit.get());
        p.set (Vocal::mode, 2.0f);
        p.set (Vocal::swing, 0.0f);
        p.setTransport (120.0, i == 0 ? 0.0 : 7.9, true);
        const auto pattern = makeChop (*kit, 0, 1, p.get (Vocal::density), 0, 2);
        const auto take = playVocal (p, 2.0, { press (0.0, 60) });
        const int offset = i == 0 ? 0 : 2400;
        const int wanted = offset + pattern.steps[0].start * 6000;
        for (int at = std::max (0, wanted - 480); at < int (take.left.size()); ++at)
            if (std::abs (take.left[size_t (at)]) > 0.002f)
            {
                onset[i] = at - wanted;
                break;
            }
    }
    check (std::abs (onset[0]) < 1500 && std::abs (onset[1]) < 1500, "the chop follows the bars of the song: " + std::to_string (onset[0]) + ", " + std::to_string (onset[1]));
}

void testVocalIsSafe()
{
    const auto kit = analyseVocal (sung (4.0, 44100.0, [] (double t) { return std::fmod (t, 0.5) < 0.4 ? 48.0 + 5.0 * std::floor (2.0 * t) : -1.0; }), 44100.0, {}, "wide");
    const auto other = analyseVocal (sung (0.3, 96000.0, [] (double) { return 70.0; }), 96000.0, {}, "tiny");
    VocalPlayer p;
    p.prepare (48000.0);
    p.setKit (kit.get());
    std::vector<float> l (512);
    std::vector<float> r (512);
    std::vector<MidiEvent> events;
    events.reserve (16);
    uint32_t dice = 9;
    const auto roll = [&dice] { dice = dice * 1664525u + 1013904223u; return float (dice >> 8) / 16777216.0f; };
    float peak = 0.0f;
    bool finite = true;
    watchedAllocations = 0;
    for (int block = 0; block < 6000; ++block)
    {
        events.clear();
        for (int i = 0; i < 3; ++i)
            if (roll() < 0.3f)
                events.push_back ({ std::min (511, i * 100 + int (90.0f * roll())), uint8_t (roll() < 0.6f ? 0x90 : roll() < 0.8f ? 0x80 : roll() < 0.5f ? 0xB0 : 0xE0), uint8_t (roll() < 0.15f ? 64 : 127.0f * roll()), uint8_t (127.0f * roll()) });
        watchAllocations = true;
        const auto index = size_t (roll() * float (vocalCount));
        p.set (index, vocalDescriptions[index].minimum + roll() * (vocalDescriptions[index].maximum - vocalDescriptions[index].minimum));
        if (block % 97 == 0)
            p.set (size_t (roll() * float (vocalCount)), std::nanf (""));
        if (block % 211 == 0)
            p.setKit (block % 422 == 0 ? other.get() : block % 633 == 0 ? nullptr : kit.get());
        if (block % 50 == 0)
            p.setTransport (40.0 + 200.0 * double (roll()), 300.0 * double (roll()), roll() < 0.5f);
        if (block % 31 == 0)
            p.audition (int (300.0f * roll()));
        p.process (l.data(), r.data(), 1 + int (511.0f * roll()), events.data(), int (events.size()));
        watchAllocations = false;
        for (size_t i = 0; i < l.size(); ++i)
        {
            finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
            peak = std::max (peak, std::max (std::abs (l[i]), std::abs (r[i])));
        }
    }
    check (finite && peak < 40.0f, "every control moving at once stays bounded, peak " + std::to_string (peak));
    check (watchedAllocations.load() == 0, "the voice player never allocates while it plays");
    p.setKit (nullptr);
    p.process (l.data(), r.data(), 512, nullptr, 0);
    p.process (l.data(), r.data(), 512, nullptr, 0);
    check (p.kitInUse() == nullptr && p.isIdle(), "an old voice is let go");
}

void testVocalSwapsWithoutClicks()
{
    const auto first = analyseVocal (sung (2.0, 48000.0, [] (double) { return 57.0; }), 48000.0, {}, "first");
    const auto second = analyseVocal (sung (2.0, 48000.0, [] (double) { return 64.0; }), 48000.0, {}, "second");
    VocalPlayer p;
    p.prepare (48000.0);
    p.setKit (first.get());
    auto all = playVocal (p, 0.5, { press (0.0, 57) }).left;
    double usual = 0.0;
    const auto bend = [&all] (size_t i) { return std::abs (double (all[i]) - 2.0 * double (all[i - 1]) + double (all[i - 2])); };
    for (size_t i = 9600; i < all.size(); ++i)
        usual = std::max (usual, bend (i));
    const size_t change = all.size();
    p.setKit (second.get());
    const auto after = playVocal (p, 0.3, {}).left;
    all.insert (all.end(), after.begin(), after.end());
    double worst = 0.0;
    for (size_t i = change; i < all.size(); ++i)
        worst = std::max (worst, bend (i));
    check (worst <= 1.05 * usual && p.kitInUse() == second.get(), "changing the voice while it sings does not click");
}

void testVocalWholeAndAudition()
{
    const auto kit = analyseVocal (sung (1.0, 48000.0, [] (double) { return 57.0; }), 48000.0, {}, "one");
    for (const bool clicked : { false, true })
    {
        VocalPlayer p;
        p.prepare (48000.0);
        p.setKit (kit.get());
        p.set (Vocal::whole, clicked ? 0.0f : 1.0f);
        if (clicked)
            p.audition (0);
        float furthest = 0.0f;
        for (int i = 0; i < 40; ++i)
        {
            playVocal (p, 0.05, i == 0 && ! clicked ? std::vector<MidiEvent> { press (0.0, 57), lift (0.02, 57) } : std::vector<MidiEvent> {});
            furthest = std::max (furthest, p.shownPlace());
        }
        check (p.isIdle() && furthest > 0.93f * float (kit->slices[0].end), std::string (clicked ? "clicking a cut" : "play whole") + " goes once to the end of the cut and stops");
    }
}

/** Steps of the chop that start while the song goes from beat to beat, with the transport told every block as a host does. */
int chopStarts (VocalPlayer& p, double from, double to, double bpm = 120.0, double jitter = 0.0)
{
    std::array<float, 64> l {};
    std::array<float, 64> r {};
    int starts = 0;
    int before = p.shownSlice();
    float place = p.shownPlace();
    for (double beat = from; beat < to - 1.0e-9; beat += 64.0 * bpm / 60.0 / 48000.0)
    {
        jitter = -jitter;
        p.setTransport (bpm, beat + jitter, true);
        p.process (l.data(), r.data(), 64, nullptr, 0);
        const int slice = p.shownSlice();
        if (slice >= 0 && (slice != before || p.shownPlace() < place))
            ++starts;
        before = slice;
        place = p.shownPlace();
    }
    return starts;
}

void testChopFollowsHostLoops()
{
    const auto kit = analyseVocal (sung (6.0, 44100.0, [] (double t) { return std::fmod (t, 1.0) < 0.8 ? 57.0 + 2.0 * std::floor (t) : -1.0; }), 44100.0, {}, "six");
    const auto pattern = makeChop (*kit, 0, 1, 1.0f, 0, 2);
    const auto expected = [&pattern] (int from, int to)
    {
        int count = 0;
        for (int i = 0; i < pattern.count; ++i)
            for (const int place : { pattern.steps[size_t (i)].start, pattern.steps[size_t (i)].start - chopSteps })
                count += place >= from && place < to ? 1 : 0;
        return count;
    };
    const auto ready = [&kit] (VocalPlayer& p)
    {
        p.prepare (48000.0);
        p.setKit (kit.get());
        p.set (Vocal::mode, 2.0f);
        p.set (Vocal::density, 1.0f);
        p.set (Vocal::swing, 0.0f);
        p.setTransport (120.0, 0.0, false);
        const auto e = press (0.0, 60);
        float l = 0.0f;
        float r = 0.0f;
        p.set (Vocal::mode, 0.0f);
        p.process (&l, &r, 1, nullptr, 0);
        p.set (Vocal::mode, 2.0f);
        p.setTransport (120.0, 3.99, true);
        p.process (&l, &r, 1, &e, 1);
    };
    for (const double length : { 1.0, 1.75, 4.0 })
    {
        VocalPlayer p;
        ready (p);
        bool every = true;
        for (int pass = 0; pass < 5; ++pass)
            every = every && chopStarts (p, 0.0, length) == expected (0, int (4.0 * length));
        check (every && expected (0, int (4.0 * length)) > 0, "a host loop of " + std::to_string (length) + " beats plays its steps on every pass");
    }
    VocalPlayer p;
    ready (p);
    const int counted = chopStarts (p, -2.0, 1.0);
    check (counted == expected (-8, 4), "a count-in before the first bar loses no steps: " + std::to_string (counted) + " of " + std::to_string (expected (-8, 4)));
}

void testChopStepsOnce()
{
    const auto kit = analyseVocal (sung (6.0, 44100.0, [] (double t) { return std::fmod (t, 1.0) < 0.8 ? 57.0 + 2.0 * std::floor (t) : -1.0; }), 44100.0, {}, "six");
    const auto pattern = makeChop (*kit, 0, 1, 1.0f, 0, 2);
    const auto run = [&kit] (const std::function<int (VocalPlayer&)>& play)
    {
        VocalPlayer p;
        p.prepare (48000.0);
        p.setKit (kit.get());
        p.set (Vocal::density, 1.0f);
        p.set (Vocal::swing, 0.0f);
        const auto e = press (0.0, 60);
        std::array<float, 64> l {};
        std::array<float, 64> r {};
        p.process (l.data(), r.data(), 64, nullptr, 0);
        p.set (Vocal::mode, 2.0f);
        p.setTransport (120.0, -0.02, true);
        p.process (l.data(), r.data(), 64, &e, 1);
        return play (p);
    };
    constexpr double end = 7.97;
    bool once = true;
    for (int i = 0; i < pattern.count; ++i)
        if (const int start = pattern.steps[size_t (i)].start; start % 2 == 1)
            for (const float late : { 0.1f, 0.3f })
                for (const float before : { 0.0f, 0.5f })
                    once = once && run ([&] (VocalPlayer& p)
                    {
                        p.set (Vocal::swing, before);
                        const double turn = (double (start) + double (late)) / 4.0;
                        int count = chopStarts (p, 0.0, turn);
                        p.set (Vocal::swing, 0.5f - before);
                        count += chopStarts (p, turn, end);
                        return count;
                    }) == pattern.count;
    check (once, "moving Swing while the chop plays neither repeats nor loses a step");
    for (const double bpm : { 10.0, 522.0 })
        check (run ([bpm] (VocalPlayer& p) { return chopStarts (p, 0.0, end, bpm); }) == pattern.count, "every step plays once at " + std::to_string (int (bpm)) + " bpm");
    check (run ([] (VocalPlayer& p) { return chopStarts (p, 0.0, end, 120.0, 0.012); }) == pattern.count, "an unsteady host position repeats no step");
}

void testWholeTurnedOffLater()
{
    const auto kit = analyseVocal (sung (1.0, 48000.0, [] (double) { return 57.0; }), 48000.0, {}, "one");
    for (const bool atStart : { false, true })
    {
        VocalPlayer p;
        p.prepare (48000.0);
        p.setKit (kit.get());
        p.set (Vocal::whole, atStart ? 1.0f : 0.0f);
        playVocal (p, 0.1, { press (0.0, 57) });
        p.set (Vocal::whole, 1.0f);
        playVocal (p, 0.1, { lift (0.05, 57) });
        p.set (Vocal::whole, 0.0f);
        playVocal (p, 3.0, {});
        check (p.isIdle(), "a key let go under Play whole ends even if Play whole is turned off");
    }
}

void testWholeTurnedOnWhileLooping()
{
    const auto kit = analyseVocal (sung (1.0, 48000.0, [] (double) { return 57.0; }), 48000.0, {}, "one");
    VocalPlayer p;
    p.prepare (48000.0);
    p.setKit (kit.get());
    playVocal (p, 0.1, { press (0.0, 57) });
    float before = p.shownPlace();
    for (int i = 0; i < 400; ++i)
    {
        playVocal (p, 0.01, {});
        if (p.shownPlace() < before)
            break;
        before = p.shownPlace();
    }
    const bool backwards = p.shownPlace() < before;
    p.set (Vocal::whole, 1.0f);
    playVocal (p, 0.05, { lift (0.0, 57) });
    playVocal (p, 0.6, {});
    check (backwards && p.isIdle(), "Play whole turned on during a loop goes on to the end instead of starting over");
}

void testImpossiblePositions()
{
    const auto kit = analyseVocal (sung (1.0, 48000.0, [] (double) { return 57.0; }), 48000.0, {}, "one");
    VocalPlayer p;
    p.prepare (48000.0);
    p.setKit (kit.get());
    p.set (Vocal::mode, 2.0f);
    std::array<float, 256> l {};
    std::array<float, 256> r {};
    const auto e = press (0.0, 60);
    p.process (l.data(), r.data(), 256, &e, 1);
    bool fine = true;
    for (const double beat : { 2.4e18, 1.0e19, 1.7e308, -1.0e300, std::nan (""), HUGE_VAL, 9.9e8, -9.9e8 })
    {
        p.setTransport (120.0, beat, true);
        p.process (l.data(), r.data(), 256, nullptr, 0);
        fine = fine && std::all_of (l.begin(), l.end(), [] (float x) { return std::isfinite (x); });
    }
    check (fine, "an impossible song position neither hangs nor breaks the chop");
}

void testVocalPatternIsRebuilt()
{
    alignas (VocalKit) std::array<std::byte, sizeof (VocalKit)> room {};
    const auto many = analyseVocal (sung (6.0, 44100.0, [] (double t) { return std::fmod (t, 0.5) < 0.4 ? 50.0 + std::floor (2.0 * t) : -1.0; }), 44100.0, {}, "many");
    const auto few = analyseVocal (sung (1.0, 44100.0, [] (double) { return 57.0; }), 44100.0, {}, "few");
    auto* place = new (room.data()) VocalKit (*many);
    VocalPlayer p;
    p.prepare (48000.0);
    p.set (Vocal::mode, 2.0f);
    p.set (Vocal::density, 1.0f);
    p.setKit (place);
    playVocal (p, 1.0, { press (0.0, 60), lift (0.8, 60) });
    p.setKit (few.get());
    playVocal (p, 0.5, {});
    place->~VocalKit();
    place = new (room.data()) VocalKit (*few);
    p.setKit (place);
    playVocal (p, 0.1, {});
    int highest = -1;
    p.setTransport (120.0, 0.0, false);
    for (int i = 0; i < 80; ++i)
    {
        playVocal (p, 0.05, i == 0 ? std::vector<MidiEvent> { press (0.0, 60) } : std::vector<MidiEvent> {});
        highest = std::max (highest, p.shownSlice());
    }
    check (many->slices.size() > 4 && highest == 0, "a new voice in the same memory gets its own chop");
    p.setKit (nullptr);
    playVocal (p, 0.1, {});
    place->~VocalKit();
}

void testVocalCancels()
{
    const auto voice = sung (3.0, 44100.0, [] (double) { return 57.0; });
    int asked = 0;
    const auto kit = analyseVocal (voice, 44100.0, {}, "stopped", VocalCutting::notes, [&asked] { return ++asked > 1; });
    check (kit->slices.empty() && asked == 2, "reading a recording stops when asked");
}

void testInsertLevel()
{
    std::array<double, 2> level {};
    for (size_t i = 0; i < 2; ++i)
    {
        Program program;
        program.patch.master.gainDb = i == 0 ? 0.0f : -9.0f;
        Engine engine;
        engine.prepare (48000.0);
        engine.publishProgram (&program);
        std::vector<float> in (256);
        std::vector<float> l (256);
        std::vector<float> r (256);
        for (int block = 0; block < 200; ++block)
        {
            for (size_t k = 0; k < in.size(); ++k)
                in[k] = 0.1f * float (std::sin (2.0 * M_PI * 440.0 * double (size_t (block) * 256 + k) / 48000.0));
            engine.setInsert (in.data(), in.data());
            engine.process (l.data(), r.data(), 256, nullptr, 0);
            if (block > 150)
                for (const float x : l)
                    level[i] += double (x) * double (x);
        }
        engine.process (l.data(), r.data(), 256, nullptr, 0);
        engine.process (l.data(), r.data(), 256, nullptr, 0);
    }
    check (level[0] > 1.0e-3 && std::abs (10.0 * std::log10 (level[0] / level[1])) < 0.1, "the voice keeps its level whatever the preset");
}

struct SynthRig
{
    Program program;
    Engine engine;

    explicit SynthRig (double rate = 48000.0)
    {
        program.patch.sample.enabled = 0.0f;
        program.patch.synth.gainDb = 0.0f;
        program.patch.synth.driftCents = 0.0f;
        program.patch.synth.freePhase = 0.0f;
        program.patch.osc1.level = 1.0f;
        program.patch.ladder.motion = 0.0f;
        program.patch.ladder.drive = 0.0f;
        program.patch.ladder.resonance = 0.0f;
        program.patch.ladder.cutoffHz = 20000.0f;
        program.patch.ladder.keyTrack = 0.0f;
        program.patch.eq.highpassHz = 30.0f;
        engine.parameters.volume = 0.0f;
        engine.parameters.dynamics = 0.0f;
        engine.prepare (rate);
        engine.setEffectsBypassed (true);
    }

    Take run (int samples, const std::vector<MidiEvent>& events)
    {
        engine.publishProgram (&program);
        waitForProgram (engine, 48000.0);
        return play (engine, samples, events);
    }
};

/** Strongest tone between the harmonics of a note, in dB below it. It starts at 200 Hz: under that, the rounding of the 30 Hz low cut is louder than any folding. */
double strayDb (const std::vector<float>& x, double hz, double rate, size_t from, size_t length)
{
    constexpr double step = 0.29;
    double stray = 1.0e-20;
    for (double at = 1.5; at < 0.46 * rate / hz; at += 1.0)
        for (double shift = -step; shift <= step; shift += step)
        {
            if ((at + shift) * hz < 200.0)
                continue;
            const double level = toneLevel (x, (at + shift) * hz, rate, from, from + length);
            stray = std::max (stray, level * level);
        }
    const double main = toneLevel (x, hz, rate, from, from + length);
    return 10.0 * std::log10 (stray / (main * main));
}

void testSynthPitchAndAliasing()
{
    for (const float wave : { 1.0f, 2.0f, 3.0f })
        for (const int note : { 28, 40, 60, 84, 103 })
        {
            SynthRig rig;
            rig.program.patch.osc1.wave = wave;
            const auto t = rig.run (48000 * 2, { { 0, 0x90, uint8_t (note), 100 } });
            const double hz = tuning::frequencyHz (note);
            const double cents = 1200.0 * std::log2 (measuredFrequency (t.left, 48000.0, 24000, 96000) / hz);
            const double stray = strayDb (t.left, hz, 48000.0, 24000, 48000);
            check (std::abs (cents) < 0.5 && stray < -75.0, "analog wave " + std::to_string (int (wave)) + " at " + std::to_string (note) + " is in tune and does not fold: " + std::to_string (cents) + " cents, " + std::to_string (stray) + " dB");
        }
    SynthRig driven;
    driven.program.patch.ladder.drive = 0.6f;
    driven.program.patch.ladder.cutoffHz = 9000.0f;
    const auto t = driven.run (48000 * 2, { { 0, 0x90, 91, 110 } });
    const double stray = strayDb (t.left, tuning::frequencyHz (91), 48000.0, 24000, 48000);
    check (stray < -60.0, "a driven ladder stays clean on a high saw: " + std::to_string (stray) + " dB");
}

void testLadderSlope()
{
    const auto levelAt = [] (float cutoff, float resonance, double probe)
    {
        SynthRig rig;
        rig.program.patch.ladder.cutoffHz = cutoff;
        rig.program.patch.ladder.resonance = resonance;
        const auto t = rig.run (72000, { { 0, 0x90, 33, 100 } });
        return 20.0 * std::log10 (toneLevel (t.left, probe, 48000.0, 24000, 72000));
    };
    const double open = levelAt (20000.0f, 0.0f, 55.0 * 32) - levelAt (20000.0f, 0.0f, 55.0 * 64);
    const double closed = levelAt (330.0f, 0.0f, 55.0 * 32) - levelAt (330.0f, 0.0f, 55.0 * 64);
    check (std::abs (closed - open - 24.0) < 2.0, "the ladder falls 24 dB per octave: " + std::to_string (closed - open));
    const double lift = levelAt (880.0f, 0.9f, 880.0) - levelAt (880.0f, 0.0f, 880.0);
    check (lift > 15.0, "resonance rings at the cutoff: +" + std::to_string (lift) + " dB");
    SynthRig wild;
    wild.program.patch.ladder.resonance = 1.0f;
    wild.program.patch.ladder.envOctaves = 8.0f;
    wild.program.patch.ladder.cutoffHz = 40.0f;
    wild.program.patch.ladder.motion = 2.0f;
    wild.program.patch.filterEnv = { 0.0005f, 0.05f, 0.0f, 0.05f };
    std::vector<MidiEvent> events;
    for (int i = 0; i < 60; ++i)
        events.push_back ({ i * 1500, uint8_t (i % 2 == 0 ? 0x90 : 0x80), uint8_t (30 + (i / 2 * 7) % 70), 120 });
    const auto t = wild.run (120000, events);
    const float most = std::abs (*std::max_element (t.left.begin(), t.left.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }));
    check (std::isfinite (most) && most < 6.0f && most > 0.01f, "full resonance with the fastest sweep stays bounded: " + std::to_string (most));
}

void testSynthEnvelopesAndClicks()
{
    SynthRig rig;
    rig.program.patch.osc1.wave = 0.0f;
    rig.program.patch.ampEnv = { 0.005f, 0.3f, 0.0f, 0.2f };
    const auto pluck = rig.run (96000, { { 0, 0x90, 60, 100 } });
    check (toneLevel (pluck.left, 261.63, 48000.0, 0, 4800) > 100.0 * toneLevel (pluck.left, 261.63, 48000.0, 24000, 28800), "an envelope without sustain dies on its own while the key is held");
    check (rig.engine.activeVoices() == 0, "and frees its voice");
    const auto jump = [] (const std::vector<float>& x)
    {
        float most = 0.0f;
        for (size_t i = 2; i < x.size(); ++i)
            most = std::max (most, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
        return most;
    };
    SynthRig sub;
    sub.program.patch.osc1.level = 0.0f;
    sub.program.patch.synth.sub = 1.0f;
    sub.program.patch.synth.subOctave = 0.0f;
    sub.program.patch.synth.legato = 1.0f;
    sub.program.patch.ampEnv = { 0.004f, 1.0f, 1.0f, 0.06f };
    setExtra (sub.engine.parameters, Extra::voiceMode, 1.0f);
    std::vector<MidiEvent> notes;
    for (int i = 0; i < 12; ++i)
    {
        const auto note = uint8_t (28 + (i * 5) % 12);
        notes.push_back ({ 9600 * i + 137, 0x90, note, uint8_t (60 + 5 * i) });
        notes.push_back ({ 9600 * i + 7000, 0x80, note, 0 });
    }
    const auto bass = sub.run (130000, notes);
    check (jump (bass.left) < 0.002f, "a mono bass starts, stops and changes note without a click: " + std::to_string (jump (bass.left)));
    float apart = 0.0f;
    for (size_t i = 0; i < bass.left.size(); ++i)
        apart = std::max (apart, std::abs (bass.left[i] - bass.right[i]));
    check (apart == 0.0f, "the sub is the same on both sides");
}

void testLegatoGlide()
{
    const auto lead = []
    {
        auto rig = std::make_unique<SynthRig>();
        rig->program.patch.osc1.wave = 0.0f;
        rig->program.patch.synth.legato = 1.0f;
        rig->program.patch.ampEnv = { 0.002f, 0.25f, 0.2f, 0.3f };
        setExtra (rig->engine.parameters, Extra::voiceMode, 1.0f);
        setExtra (rig->engine.parameters, Extra::glide, 0.2f);
        auto t = rig->run (96000, { { 0, 0x90, 60, 100 }, { 48000, 0x90, 67, 100 }, { 60000, 0x80, 60, 0 } });
        return std::pair { std::move (t), std::move (rig) };
    };
    const auto level = [] (const Take& t, size_t from, size_t to)
    {
        float most = 0.0f;
        for (size_t i = from; i < to; ++i)
            most = std::max (most, std::abs (t.left[i]));
        return most;
    };
    const auto [tied, rig] = lead();
    check (level (tied, 48000, 53000) < 1.2f * level (tied, 40000, 47000), "tied notes do not strike the envelope again");
    const double middle = measuredFrequency (tied.left, 48000.0, 49000, 51000);
    const double landed = measuredFrequency (tied.left, 48000.0, 60000, 90000);
    check (middle > 270.0 && middle < 385.0 && std::abs (1200.0 * std::log2 (landed / tuning::frequencyHz (67))) < 1.0, "they slide and land in tune: " + std::to_string (middle) + ", " + std::to_string (landed) + " Hz");
    check (rig->engine.activeVoices() == 1, "one voice sings both");

    SynthRig again;
    again.program.patch.osc1.wave = 0.0f;
    again.program.patch.synth.legato = 1.0f;
    again.program.patch.synth.vibratoCents = 40.0f;
    again.program.patch.synth.vibratoHz = 5.0f;
    again.program.patch.synth.vibratoDelay = 0.5f;
    again.program.patch.ampEnv = { 0.002f, 0.25f, 1.0f, 0.5f };
    setExtra (again.engine.parameters, Extra::voiceMode, 1.0f);
    const auto t = again.run (120000, { { 0, 0x90, 69, 100 }, { 67200, 0x80, 69, 0 }, { 72000, 0x90, 69, 100 } });
    const auto sway = [&t] (size_t from)
    {
        double lowest = 1.0e9;
        double highest = 0.0;
        for (size_t i = from; i < from + 19200; i += 2400)
        {
            const double hz = measuredFrequency (t.left, 48000.0, i, i + 2400);
            lowest = std::min (lowest, hz);
            highest = std::max (highest, hz);
        }
        return 1200.0 * std::log2 (highest / lowest);
    };
    check (sway (48000) > 40.0 && sway (72480) < 4.0, "a note struck during the last one waits for its vibrato again (" + std::to_string (sway (48000)) + " and " + std::to_string (sway (72480)) + " cents)");
}

void testSynthLeavesOthersAlone()
{
    Engine engine;
    check (engine.parameters.get (Extra::layerSynth) == 0.0f && engine.parameters.get (Extra::spacePlace) == 0.0f && std::string (parameterDescriptions[parameterDescriptions.size() - 2].id) == "layerSynth"
               && std::string (parameterDescriptions.back().id) == "spacePlace",
           "the newest parameters close the list and start neutral");
    SynthRig rig;
    setExtra (rig.engine.parameters, Extra::layerSynth, layerOffDb);
    const auto t = rig.run (24000, { { 0, 0x90, 60, 100 } });
    check (*std::max_element (t.left.begin(), t.left.end()) == 0.0f, "its knob turns the layer off");
    watchedAllocations = 0;
    SynthRig busy;
    busy.program.patch.synth.unison = 5.0f;
    busy.program.patch.osc2 = { 1.0f, 3.0f, 12.0f, 4.0f };
    busy.program.patch.osc3 = { 1.0f, 1.5f, -12.0f, -4.0f };
    busy.program.patch.synth.formant = 0.5f;
    busy.program.patch.synth.vibratoCents = 20.0f;
    std::vector<MidiEvent> chord;
    for (int i = 0; i < 8; ++i)
        chord.push_back ({ 10 * i, 0x90, uint8_t (40 + 6 * i), 100 });
    busy.run (48000, chord);
    check (watchedAllocations.load() == 0, "it never allocates while it plays");
}

void testSampleLayerOwnEnvelope()
{
    const auto early = [] (float attack)
    {
        auto f = sineFixture (69, 440.0, 48000.0, 3.0);
        f->program.patch.sample.attack = attack;
        f->program.baseAttack = 1.0f;
        Engine e;
        e.parameters.attack = 1.0f;
        e.prepare (48000.0);
        e.setEffectsBypassed (true);
        e.publishProgram (&f->program);
        waitForProgram (e, 48000.0);
        return toneLevel (play (e, 24000, { { 0, 0x90, 69, 100 } }).left, 440.0, 48000.0, 2400, 7200);
    };
    check (early (0.0f) > 5.0 * early (2.0f), "a recording can open with its own attack");
}

void testBlendAddsTwoSounds()
{
    const auto rig = [] (float wave) { auto r = std::make_unique<SynthRig>(); r->program.patch.osc1.wave = wave; r->program.patch.synth.gainDb = -12.0f; return r; };
    const std::vector<MidiEvent> notes { { 0, 0x90, 60, 100 }, { 20000, 0x80, 60, 0 } };
    const auto a = rig (0.0f)->run (48000, notes);
    const auto b = rig (2.0f)->run (48000, notes);
    auto first = rig (0.0f);
    auto second = rig (2.0f);
    first->engine.publishProgram (&first->program);
    waitForProgram (first->engine, 48000.0);
    Blend blend;
    blend.prepare (48000.0, 100);
    blend.second.setEffectsBypassed (true);
    blend.second.parameters.volume = 0.0f;
    blend.second.publishProgram (&second->program);
    waitForProgram (blend.second, 48000.0);
    Take both;
    both.left.resize (48000);
    both.right.resize (48000);
    float apart = 0.0f;
    for (int start = 0; start < 48000; start += 240)
    {
        std::vector<MidiEvent> now;
        for (auto e : notes)
            if (e.sample >= start && e.sample < start + 240)
                now.push_back ({ e.sample - start, e.status, e.data1, e.data2 });
        first->engine.process (both.left.data() + start, both.right.data() + start, 240, now.data(), int (now.size()));
        blend.process (first->engine, both.left.data() + start, both.right.data() + start, 240, now.data(), now.size(), true);
    }
    for (size_t i = 240; i < both.left.size(); ++i)
        apart = std::max (apart, std::abs (both.left[i] - a.left[i] - 0.7f * b.left[i]));
    check (apart < 1.0e-4f, "a blend is the first sound plus the second at the Blend level: " + std::to_string (apart));
}

/** Runs everything, or one share of it: "2/4" is the second of four, so the shares can run side by side. */
/** What an independent reading of the synth layer found: each case failed before its fix. */
void testSynthEdges()
{
    {
        SynthRig rig;
        rig.program.patch.osc1.wave = 0.0f;
        rig.program.patch.ampEnv.sustain = 1.0f;
        const auto take = rig.run (36000, { { 0, 0x90, 45, 100 }, { 24000, 0xB0, 123, 0 } });
        float usual = 0.0f;
        float worst = 0.0f;
        for (size_t i = 12000; i < 23000; ++i)
            usual = std::max (usual, std::abs (take.left[i] - take.left[i - 1]));
        for (size_t i = 24000; i < 36000; ++i)
            worst = std::max (worst, std::abs (take.left[i] - take.left[i - 1]));
        check (worst < 1.5f * usual, "a cut synth note reaches silence without a step (" + std::to_string (worst / usual) + " of the usual one)");
    }
    {
        SynthRig rig;
        rig.program.patch.synth.sub = 1.0f;
        rig.program.patch.synth.subShape = 1.0f;
        rig.program.patch.synth.subOctave = 0.0f;
        rig.program.patch.osc1.level = 0.0f;
        const auto take = rig.run (48000, { { 0, 0x90, 96, 100 } });
        const double stray = strayDb (take.left, tuning::frequencyHz (96, 0.0), 48000.0, 16000, 24000);
        check (stray < -75.0, "a shaped sub does not fold back at the top (" + std::to_string (stray) + " dB)");
    }
    {
        SynthRig rig;
        rig.program.patch.synth.legato = 1.0f;
        rig.program.patch.synth.gainDb = -40.0f;
        rig.program.patch.ampEnv.release = 3.0f;
        rig.program.patch.fm.gainDb = 0.0f;
        setExtra (rig.engine.parameters, Extra::voiceMode, 1.0f);
        const auto take = rig.run (96000, { { 0, 0x90, 60, 100 }, { 24000, 0x80, 60, 0 }, { 72000, 0x90, 67, 100 } });
        const double second = toneLevel (take.left, tuning::frequencyHz (67, 0.0), 48000.0, 74000, 94000);
        const double first = toneLevel (take.left, tuning::frequencyHz (60, 0.0), 48000.0, 2000, 22000);
        check (second > 0.3 * first, "a separate legato note strikes the other layers again (" + std::to_string (second / first) + " of the first)");
    }
    {
        SynthRig rig;
        rig.program.patch.synth.legato = 1.0f;
        rig.program.patch.osc1.wave = 0.0f;
        rig.program.patch.ampEnv.sustain = 1.0f;
        setExtra (rig.engine.parameters, Extra::voiceMode, 1.0f);
        setExtra (rig.engine.parameters, Extra::mpe, 1.0f);
        setExtra (rig.engine.parameters, Extra::glide, 0.5f);
        const auto bend = uint32_t (8192 + 2048);
        const auto take = rig.run (96000, { { 0, 0xE1, uint8_t (bend & 127u), uint8_t (bend >> 7) },
                                            { 0, 0x91, 60, 100 },
                                            { 24000, 0x92, 62, 100 } });
        const double from = tuning::frequencyHz (72, 0.0);
        const double start = toneLevel (take.left, from * 0.985, 48000.0, 24050, 24850);
        const double landed = toneLevel (take.left, tuning::frequencyHz (62, 0.0), 48000.0, 60000, 90000);
        check (start > 0.4 * landed && landed > 0.01, "a slide between two channels leaves from the bent note (" + std::to_string (start / landed) + ")");
    }
}

/** A song may start on its first sample, as an export does: the first note must have the level of the rest. */
void testFirstNoteHasItsLevel()
{
    const std::vector<MidiEvent> events { { 0, 0x90, 60, 100 } };
    const auto first = [&events] (bool waited)
    {
        SynthRig rig;
        rig.program.patch.master.gainDb = -12.0f;
        rig.engine.publishProgram (&rig.program);
        if (waited)
            waitForProgram (rig.engine, 48000.0);
        return play (rig.engine, 9600, events);
    };
    const auto early = first (false);
    const auto late = first (true);
    float difference = 0.0f;
    for (size_t i = 0; i < early.left.size(); ++i)
        difference = std::max (difference, std::abs (early.left[i] - late.left[i]));
    check (difference < 1.0e-4f, "the first note of an export has its level from the first sample (" + std::to_string (difference) + ")");
}

/** Two takes of a note out of phase cancel in the middle of the crossfade; an aligned preset waits for the later one. */
void testAlignedLayersNeverCancel()
{
    const double rate = 48000.0;
    const double hz = 261.6256;
    Fixture both;
    both.set.zones.push_back (std::move (sineFixture (60, hz, rate, 1.0, 0.0, 0.4f, 1, 64)->set.zones[0]));
    both.set.zones.push_back (std::move (sineFixture (60, hz, rate, 1.0, 2.8, 0.4f, 65, 127)->set.zones[0]));
    both.set.zones[0].louderLagSeconds = 2.8 / (2.0 * M_PI * hz);
    both.program.samples = &both.set;
    const auto range = [&] (float aligned)
    {
        both.program.patch.sample.aligned = aligned;
        double lowest = 1.0e9;
        double highest = 0.0;
        for (int vel = 30; vel <= 100; vel += 5)
        {
            Engine e;
            e.parameters.dynamics = 0.0f;
            e.prepare (rate);
            e.publishProgram (&both.program);
            waitForProgram (e, rate);
            const double level = toneLevel (play (e, 9600, { { 0, 0x90, 60, uint8_t (vel) } }).left, hz, rate, 2400, 9600);
            lowest = std::min (lowest, level);
            highest = std::max (highest, level);
        }
        return 20.0 * std::log10 (highest / lowest);
    };
    const double aligned = range (1.0f);
    const double plain = range (0.0f);
    check (aligned < 0.2 && plain > 6.0, "aligned layers keep their level at every touch (" + std::to_string (aligned) + " dB, against " + std::to_string (plain) + ")");

    Fixture three;
    constexpr std::array<double, 3> late { 0.0, 0.006, 0.002 };
    for (int i = 0; i < 3; ++i)
    {
        std::vector<float> data (24000, 0.0f);
        const auto silent = size_t (std::lround (late[size_t (i)] * rate));
        for (size_t n = silent; n < data.size(); ++n)
            data[n] = 0.4f * float (std::cos (2.0 * M_PI * hz * double (n - silent) / rate));
        const float* channels[1] = { data.data() };
        auto z = makeZone (channels, 1, int64_t (data.size()), rate, SampleFormat::float32);
        z.rootNote = 60;
        z.lowVelocity = 1 + 42 * i;
        z.highVelocity = 42 + 42 * i;
        three.set.zones.push_back (std::move (z));
    }
    three.set.zones[0].louderLagSeconds = -0.006;
    three.set.zones[0].waitSeconds = 0.006;
    three.set.zones[1].louderLagSeconds = 0.004;
    three.set.zones[2].waitSeconds = 0.004;
    three.program.samples = &three.set;
    three.program.patch.sample.aligned = 1.0f;
    double largest = 0.0;
    double before = 0.0;
    for (int vel = 10; vel <= 120; ++vel)
    {
        Engine e;
        e.parameters.dynamics = 0.0f;
        e.prepare (rate);
        e.publishProgram (&three.program);
        waitForProgram (e, rate);
        const auto t = play (e, 2400, { { 0, 0x90, 60, uint8_t (vel) } });
        double start = 0.0;
        double sum = 0.0;
        double total = 0.0;
        for (size_t i = 0; i < t.left.size(); ++i)
            total += double (t.left[i]) * t.left[i];
        for (size_t i = 0; i < t.left.size() && sum < 0.05 * total; ++i, start = double (i))
            sum += double (t.left[i]) * t.left[i];
        if (vel > 10)
            largest = std::max (largest, std::abs (start - before) / rate * 1000.0);
        before = start;
    }
    check (largest < 0.1, "the start of an aligned note moves gradually with touch (" + std::to_string (largest) + " ms at most)");
}

void testWaitingNoteKeepsItsVoice()
{
    const double rate = 48000.0;
    const double root = 261.6256;
    auto f = sineFixture (60, root, rate, 3.0, 0.0, 0.4f);
    f->set.zones[0].waitSeconds = 0.008;
    f->program.patch.sample.aligned = 1.0f;
    Engine e;
    e.parameters.dynamics = 1.0f;
    e.parameters.release = 8.0f;
    e.prepare (rate);
    e.publishProgram (&f->program);
    waitForProgram (e, rate);
    std::vector<MidiEvent> events;
    for (int i = 0; i < 48; ++i)
        events.push_back ({ 0, 0x90, uint8_t (10 + i), 1 });
    for (int i = 0; i < 48; ++i)
        events.push_back ({ 4800, 0x80, uint8_t (10 + i), 0 });
    for (int i = 0; i < 48; ++i)
        events.push_back ({ 4800, 0x90, uint8_t (10 + i), 1 });
    events.push_back ({ 9600, 0x90, 72, 127 });
    events.push_back ({ 9696, 0x90, 74, 127 });
    const auto t = play (e, 14400, events);
    const double first = toneLevel (t.left, root * 2.0, rate, 10560, 14400);
    const double second = toneLevel (t.left, root * std::pow (2.0, 14.0 / 12.0), rate, 10560, 14400);
    check (first > 0.8 * second && second > 0.05, "with every voice busy, a note that still waits is not taken by the next one (" + std::to_string (first) + " and " + std::to_string (second) + ")");
}

int main (int argc, char* argv[])
{
    std::vector<std::function<void()>> all {
        testVocalPitchAndFormant, testVocalOctave, testVocalCuts, testVocalPlaying, testSpokenPhrases, testChopPatterns, testVocalIsSafe, testVocalSwapsWithoutClicks,
        testVocalWholeAndAudition, testChopFollowsHostLoops, testChopStepsOnce, testWholeTurnedOffLater, testWholeTurnedOnWhileLooping,
        testImpossiblePositions, testVocalPatternIsRebuilt, testVocalCancels, testInsertLevel, testSynthPitchAndAliasing, testLadderSlope,
        testSynthEnvelopesAndClicks, testLegatoGlide, testSynthEdges, testFirstNoteHasItsLevel, testSynthLeavesOthersAlone, testSampleLayerOwnEnvelope, testBlendAddsTwoSounds, testGlideAndMono,
        testMpeBendsOneNote, testWheelAddsVibrato, testHalfTime, testMoves, testEqCurves, testEqMute, testEqualizer, testEveryRouteIsSafe, testDrawnWave,
        testInstantAttack, testModulationIsAudibleAndSmooth, testHumanVariesRepeatedNotes, testLayersAndStudio, testSpaceMatchesDirectConvolution,
        testSpaceSwitchesWithoutClicks, testFmIsInharmonicTunedAndEnds, testFmStaysBelowNyquist, testEveryEffectIsHeardAndSafe, testEffectsGoIdle,
        testEchoFollowsTempo, testKnobsMoveSynthLayers, testChoirHasFormants, testLoudChordsStayBelowFullScale, testCurve, testInterpolatorEdges,
        testNoClicks, testRepeatDoesNotExtendTail, testPedalDuringLoad, testBendRangeChange, testNoAllocations, testVelocityLayers, testAlignedLayersNeverCancel, testWaitingNoteKeepsItsVoice, testProgramSwitch,
        testInt16Storage, testIdleInSilence, testFullPatchIsStable, testPartialStartsAtPhaseZero, testFeltBypassAboveNyquist, testHaloPairBeatsSlowly,
        testHaloWidthAndHarmonics, testBellTailRingsAfterRelease, testPadLowsAreMonoAndVoicesEnd, testPadMovesWithoutChangingPitch,
        testShimmerSurvivesBendAndKeepsPolyphony, testEllipticLowpass, testColorLoudnessMatched, testDegradeSilentInSilence, testColorLevelIsKept,
        testDenormalGuard,
    };
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int note : { 57, 69, 70, 84, 100 })
            all.push_back ([=] { testSampleTuning (rate, note, 0.0); });
    all.push_back ([] { testSampleTuning (48000.0, 69, 10.0); });
    all.push_back ([] { testSampleTuning (48000.0, 69, -7.5); });
    for (int note : { 45, 69, 84, 96 })
        all.push_back ([=] { testSynthTuning (note); });
    int share = 1;
    int shares = 1;
    if (argc > 1 && (std::sscanf (argv[1], "%d/%d", &share, &shares) != 2 || shares < 1 || share < 1 || share > shares))
    {
        std::printf ("usage: ekaterina_engine_tests [share/shares]\n");
        return 2;
    }
    for (size_t i = size_t (share - 1); i < all.size(); i += size_t (shares))
        all[i]();
    std::printf ("\n%s: %d failures\n", failures == 0 ? "OK" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
