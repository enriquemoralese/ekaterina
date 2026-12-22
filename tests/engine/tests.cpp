#include "Denormals.h"
#include "Engine.h"
#include "Tuning.h"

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
    c.prepare();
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

int main()
{
    testGlideAndMono();
    testMpeBendsOneNote();
    testWheelAddsVibrato();
    testEveryRouteIsSafe();
    testModulationIsAudibleAndSmooth();
    testHumanVariesRepeatedNotes();
    testLayersAndStudio();
    testSpaceMatchesDirectConvolution();
    testSpaceSwitchesWithoutClicks();
    testFmIsInharmonicTunedAndEnds();
    testFmStaysBelowNyquist();
    testEveryEffectIsHeardAndSafe();
    testEffectsGoIdle();
    testEchoFollowsTempo();
    testKnobsMoveSynthLayers();
    testChoirHasFormants();
    testLoudChordsStayBelowFullScale();
    testCurve();
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int note : { 57, 69, 70, 84, 100 })
            testSampleTuning (rate, note, 0.0);
    testSampleTuning (48000.0, 69, 10.0);
    testSampleTuning (48000.0, 69, -7.5);
    for (int note : { 45, 69, 84, 96 })
        testSynthTuning (note);
    testInterpolatorEdges();
    testNoClicks();
    testRepeatDoesNotExtendTail();
    testPedalDuringLoad();
    testBendRangeChange();
    testNoAllocations();
    testVelocityLayers();
    testProgramSwitch();
    testInt16Storage();
    testIdleInSilence();
    testFullPatchIsStable();
    testPartialStartsAtPhaseZero();
    testFeltBypassAboveNyquist();
    testHaloPairBeatsSlowly();
    testHaloWidthAndHarmonics();
    testBellTailRingsAfterRelease();
    testPadLowsAreMonoAndVoicesEnd();
    testPadMovesWithoutChangingPitch();
    testShimmerSurvivesBendAndKeepsPolyphony();
    testEllipticLowpass();
    testColorLoudnessMatched();
    testDegradeSilentInSilence();
    testColorLevelIsKept();
    testDenormalGuard();
    std::printf ("\n%s: %d failures\n", failures == 0 ? "OK" : "FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
