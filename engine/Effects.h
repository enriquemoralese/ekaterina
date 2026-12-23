#pragma once

#include "Color.h"
#include "Drift.h"
#include "Filters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ekaterina
{
inline constexpr std::array<double, 8> echoBeats { 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0 };
inline constexpr std::array<double, 4> pumpBeats { 0.5, 1.0, 2.0, 4.0 };

struct EffectSettings
{
    float drive = 0.0f;
    float driveTone = 0.5f;
    float lofi = 0.0f;
    float lofiGrit = 0.3f;
    float tape = 0.0f;
    float tapeAge = 0.3f;
    float chorus = 0.0f;
    float chorusRate = 0.4f;
    float echo = 0.0f;
    float echoTime = 4.0f;
    float echoRepeats = 0.4f;
    float pump = 0.0f;
    float pumpRate = 1.0f;
    float air = 0.0f;
    float width = 1.0f;
};

class EffectsRack
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& line : tapeLine)
            line.allocate (int (0.06 * fs));
        for (auto& line : chorusLine)
            line.allocate (int (0.06 * fs));
        for (auto& line : echoLine)
            line.allocate (int (maxEchoSeconds * fs));
        for (auto& c : driveChannel)
            c.oversampler.setup (fs);
        reset();
    }

    void reset() noexcept
    {
        for (auto* set : { &tapeLine, &chorusLine, &echoLine })
            for (auto& line : *set)
                line.clear();
        resetDrive();
        lofiFade = 1.0f;
        for (auto& b : airShelf)
            b.reset();
        for (auto& f : tapeFilter)
            f.reset();
        for (auto& f : echoLow)
            f.reset();
        for (auto& f : echoHigh)
            f.reset();
        wow.start (0x51f15eedu, 0.9, fs);
        slowWow.start (0x7a11deedu, 2.6, fs);
        flutterPhase = 0.0;
        chorusPhase = 0.0;
        lofiApplied = -1.0f;
        gritApplied = -1.0f;
        airApplied = 1000.0f;
        quietSamples = 0;
        idle = true;
    }

    void snap (const EffectSettings& target) noexcept
    {
        now = target;
        echoDelay = echoTarget = delayFor (target);
        echoFade = 1.0f;
    }

    void setTransport (double beatsPerMinute, double beatPosition, bool rolling) noexcept
    {
        bpm = std::clamp (std::isfinite (beatsPerMinute) ? beatsPerMinute : 140.0, 40.0, 300.0);
        if (rolling && std::isfinite (beatPosition))
            beats = beatPosition;
    }

    bool isIdle() const noexcept { return idle; }
    float pumpGain() const noexcept { return lastPump; }
    double beatNow() const noexcept { return beats; }
    double tempo() const noexcept { return bpm; }

    void color (float* l, float* r, int n, const EffectSettings& target) noexcept
    {
        follow (target, n);
        idle = false;
        if (now.drive > 0.0f)
            processDrive (l, r, n);
        else if (driveRunning)
            resetDrive();
        if (now.lofi > 0.0f)
            processLofi (l, r, n);
        else
            lofiApplied = -1.0f;
    }

    void motion (float* l, float* r, int n) noexcept
    {
        float input = 0.0f;
        for (int i = 0; i < n; ++i)
            input = std::max ({ input, std::abs (l[i]), std::abs (r[i]) });
        if (std::abs (now.air) > 0.01f)
            processAir (l, r, n);
        processTape (l, r, n);
        processChorus (l, r, n);
        processEcho (l, r, n);
        float output = 0.0f;
        for (int i = 0; i < n; ++i)
            output = std::max ({ output, std::abs (l[i]), std::abs (r[i]) });
        quietSamples = std::max (input, output) < 1.0e-6f ? quietSamples + n : 0;
        if (quietSamples > int (echoDelay + 0.1 * fs))
            reset();
    }

    void finish (float* l, float* r, int n) noexcept
    {
        const double period = pumpBeats[size_t (std::clamp (int (std::lround (now.pumpRate)), 0, int (pumpBeats.size()) - 1))];
        const double beatStep = bpm / 60.0 / fs;
        const bool pumping = now.pump > 0.0f;
        const bool widening = std::abs (now.width - 1.0f) > 0.001f;
        const float smoothing = float (1.0 - std::exp (-1.0 / (0.004 * fs)));
        for (int i = 0; i < n; ++i)
        {
            if (pumping)
            {
                const double phase = beats / period - std::floor (beats / period);
                const float rise = float (std::min (1.0, phase / 0.72));
                const float shape = rise * rise * (3.0f - 2.0f * rise);
                lastPump += smoothing * (1.0f - now.pump * (1.0f - shape) - lastPump);
                l[i] *= lastPump;
                r[i] *= lastPump;
            }
            if (widening)
            {
                const float mid = 0.5f * (l[i] + r[i]);
                const float side = 0.5f * (l[i] - r[i]) * now.width;
                l[i] = mid + side;
                r[i] = mid - side;
            }
            beats += beatStep;
        }
        if (! pumping)
            lastPump = 1.0f;
    }

    void advanceBeats (int n) noexcept { beats += n * bpm / 60.0 / fs; }

private:
    static constexpr double maxEchoSeconds = 3.2;

    struct Line
    {
        std::vector<float> buffer;
        int write = 0;
        int mask = 0;

        void allocate (int minimum)
        {
            int size = 16;
            while (size < minimum + 8)
                size <<= 1;
            buffer.assign (size_t (size), 0.0f);
            mask = size - 1;
            write = 0;
        }
        void clear() noexcept { std::fill (buffer.begin(), buffer.end(), 0.0f); }
        inline void push (float x) noexcept
        {
            buffer[size_t (write)] = x;
            write = (write + 1) & mask;
        }
        inline float at (int delay) const noexcept { return buffer[size_t ((write - delay) & mask)]; }
        inline float read (double delay) const noexcept
        {
            const double d = std::max (2.0, delay);
            const int whole = int (d);
            const float t = float (d - whole);
            const float y0 = at (whole - 1);
            const float y1 = at (whole);
            const float y2 = at (whole + 1);
            const float y3 = at (whole + 2);
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        }
    };

    struct DriveChannel
    {
        Oversampler oversampler;
        SoftClipper clipper;
        StateVariableFilter tone;
        double dcInput = 0.0;
        double dcOutput = 0.0;
    };

    static float entry (float amount) noexcept { return std::min (1.0f, amount / 0.03f); }

    void resetDrive() noexcept
    {
        for (auto& c : driveChannel)
        {
            c.oversampler.reset();
            c.clipper.setBias (0.22);
            c.clipper.reset();
            c.tone.reset();
            c.dcInput = 0.0;
            c.dcOutput = 0.0;
        }
        driveRunning = false;
    }

    void follow (const EffectSettings& t, int n) noexcept
    {
        const float c = float (1.0 - std::exp (-double (n) / (0.03 * fs)));
        const auto glide = [c] (float& value, float target, float close)
        {
            value += c * (target - value);
            if (std::abs (target - value) < close)
                value = target;
        };
        glide (now.drive, t.drive, 1.0e-4f);
        glide (now.driveTone, t.driveTone, 1.0e-3f);
        glide (now.lofi, t.lofi, 1.0e-4f);
        glide (now.lofiGrit, t.lofiGrit, 1.0e-3f);
        glide (now.tape, t.tape, 1.0e-4f);
        glide (now.tapeAge, t.tapeAge, 1.0e-3f);
        glide (now.chorus, t.chorus, 1.0e-4f);
        glide (now.chorusRate, t.chorusRate, 1.0e-3f);
        glide (now.echo, t.echo, 1.0e-4f);
        glide (now.echoRepeats, t.echoRepeats, 1.0e-3f);
        glide (now.pump, t.pump, 1.0e-4f);
        glide (now.air, t.air, 1.0e-3f);
        glide (now.width, t.width, 1.0e-4f);
        now.echoTime = t.echoTime;
        now.pumpRate = t.pumpRate;
    }

    double delayFor (const EffectSettings& s) const noexcept
    {
        const auto index = size_t (std::clamp (int (std::lround (s.echoTime)), 0, int (echoBeats.size()) - 1));
        return std::min (echoBeats[index] * 60.0 / bpm, maxEchoSeconds - 0.05) * fs;
    }

    void processDrive (float* l, float* r, int n) noexcept
    {
        driveRunning = true;
        const double gain = std::pow (10.0, 32.0 * now.drive / 20.0);
        constexpr double nominal = 0.18;
        const double level = nominal / std::tanh (gain * nominal);
        const double toneHz = 2200.0 * std::pow (8.0, double (now.driveTone));
        const float wet = entry (now.drive);
        float* data[2] = { l, r };
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& c = driveChannel[ch];
            c.tone.setup (toneHz, fs);
            for (int i = 0; i < n; ++i)
            {
                const double x = data[ch][i];
                const double y = level * c.oversampler.process (x, [&c, gain] (double v) { return c.clipper.process (gain * v); });
                c.dcOutput = y - c.dcInput + 0.9985 * c.dcOutput;
                c.dcInput = y;
                data[ch][i] = float (x + wet * (double (c.tone.lowpass (float (c.dcOutput))) - x));
            }
        }
    }

    void designLofi (Degrade& target) noexcept
    {
        Patch::Degrade d;
        d.rateHz = float (26000.0 * std::pow (4200.0 / 26000.0, double (now.lofi)));
        d.smooth = 1.0f - 0.55f * now.lofiGrit;
        d.bits = 15.0f - 7.0f * now.lofiGrit;
        d.noise = 0.05f * now.lofiGrit * now.lofi;
        target.configure (d, fs);
        lofiApplied = now.lofi;
        gritApplied = now.lofiGrit;
    }

    void processLofi (float* l, float* r, int n) noexcept
    {
        if (lofiApplied < 0.0f)
        {
            designLofi (degrade[lofiActive]);
            lofiFade = 1.0f;
        }
        else if (lofiFade >= 1.0f && (std::abs (now.lofi - lofiApplied) > 5.0e-4f || std::abs (now.lofiGrit - gritApplied) > 2.0e-3f))
        {
            lofiActive = 1 - lofiActive;
            designLofi (degrade[lofiActive]);
            lofiFade = 0.0f;
        }
        const float wet = entry (now.lofi);
        const float fadeStep = float (1.0 / (0.015 * fs));
        for (int start = 0; start < n; start += lofiChunk)
        {
            const int count = std::min (lofiChunk, n - start);
            const bool fading = lofiFade < 1.0f;
            std::array<std::array<float, lofiChunk>, 2> fresh {};
            std::array<std::array<float, lofiChunk>, 2> old {};
            std::copy (l + start, l + start + count, fresh[0].begin());
            std::copy (r + start, r + start + count, fresh[1].begin());
            if (fading)
            {
                old = fresh;
                degrade[1 - lofiActive].process (old[0].data(), old[1].data(), count);
            }
            degrade[lofiActive].process (fresh[0].data(), fresh[1].data(), count);
            for (int i = 0; i < count; ++i)
            {
                const auto k = size_t (i);
                float left = fresh[0][k];
                float right = fresh[1][k];
                if (fading)
                {
                    lofiFade = std::min (1.0f, lofiFade + fadeStep);
                    left = old[0][k] + lofiFade * (left - old[0][k]);
                    right = old[1][k] + lofiFade * (right - old[1][k]);
                }
                l[start + i] += wet * (left - l[start + i]);
                r[start + i] += wet * (right - r[start + i]);
            }
        }
    }

    void processAir (float* l, float* r, int n) noexcept
    {
        if (std::abs (now.air - airApplied) > 0.02f)
        {
            for (auto& b : airShelf)
                b.setShelf (true, 6500.0, now.air, fs);
            airApplied = now.air;
        }
        for (int i = 0; i < n; ++i)
        {
            l[i] = airShelf[0].process (l[i]);
            r[i] = airShelf[1].process (r[i]);
        }
    }

    void processTape (float* l, float* r, int n) noexcept
    {
        const bool on = now.tape > 0.0f;
        const float wet = entry (now.tape);
        const double depth = 0.0032 * fs * now.tape * now.tape + 0.0004 * fs * now.tape;
        const double cutoff = 17000.0 * std::pow (4200.0 / 17000.0, double (now.tapeAge));
        if (on)
            for (auto& f : tapeFilter)
                f.setup (cutoff, fs, 0.62);
        const double startOffset = tapeOffset;
        tapeOffset = depth * (0.7 * wow.advance (n) + 1.3 * slowWow.advance (n));
        const double step = (tapeOffset - startOffset) / n;
        for (int i = 0; i < n; ++i)
        {
            tapeLine[0].push (l[i]);
            tapeLine[1].push (r[i]);
            if (! on)
                continue;
            flutterPhase += 2.0 * M_PI * 6.3 / fs;
            if (flutterPhase > 2.0 * M_PI)
                flutterPhase -= 2.0 * M_PI;
            const double offset = 0.012 * fs + startOffset + step * (i + 1) + 0.035 * depth * std::sin (flutterPhase);
            l[i] += wet * (tapeFilter[0].lowpass (tapeLine[0].read (offset)) - l[i]);
            r[i] += wet * (tapeFilter[1].lowpass (tapeLine[1].read (offset + 0.06 * tapeOffset)) - r[i]);
        }
    }

    void processChorus (float* l, float* r, int n) noexcept
    {
        const bool on = now.chorus > 0.0f;
        const double rate = 0.12 * std::pow (45.0, double (now.chorusRate));
        const double depth = 0.0026 * fs / std::sqrt (1.0 + rate);
        const float wet = 0.75f * now.chorus;
        const float dry = 1.0f - 0.35f * now.chorus;
        for (int i = 0; i < n; ++i)
        {
            chorusLine[0].push (l[i]);
            chorusLine[1].push (r[i]);
            if (! on)
                continue;
            chorusPhase += 2.0 * M_PI * rate / fs;
            if (chorusPhase > 2.0 * M_PI)
                chorusPhase -= 2.0 * M_PI;
            const double a = std::sin (chorusPhase);
            const double b = std::sin (chorusPhase + 2.0943951);
            const double c = std::sin (chorusPhase + 4.1887902);
            const float left = chorusLine[0].read (0.0075 * fs + depth * a) + 0.6f * chorusLine[1].read (0.0121 * fs + depth * c);
            const float right = chorusLine[1].read (0.0091 * fs + depth * b) + 0.6f * chorusLine[0].read (0.0139 * fs - depth * a);
            l[i] = dry * l[i] + wet * left;
            r[i] = dry * r[i] + wet * right;
        }
    }

    void processEcho (float* l, float* r, int n) noexcept
    {
        const double wanted = delayFor (now);
        if (echoFade >= 1.0f && std::abs (wanted - echoTarget) > 1.0)
        {
            echoDelay = echoTarget;
            echoTarget = wanted;
            echoFade = 0.0f;
        }
        for (auto& f : echoLow)
            f.setup (4200.0, fs, 0.6);
        for (auto& f : echoHigh)
            f.setup (260.0, fs, 0.6);
        const float fadeStep = float (1.0 / (0.05 * fs));
        const float feedback = 0.88f * now.echoRepeats;
        const bool running = now.echo > 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float first = echoLine[0].read (echoTarget);
            float second = echoLine[1].read (echoTarget);
            if (echoFade < 1.0f)
            {
                first = echoFade * first + (1.0f - echoFade) * echoLine[0].read (echoDelay);
                second = echoFade * second + (1.0f - echoFade) * echoLine[1].read (echoDelay);
                echoFade = std::min (1.0f, echoFade + fadeStep);
                if (echoFade >= 1.0f)
                    echoDelay = echoTarget;
            }
            const float send = running ? 0.5f * (l[i] + r[i]) : 0.0f;
            echoLine[0].push (echoHigh[0].highpass (echoLow[0].lowpass (send + feedback * second)));
            echoLine[1].push (echoHigh[1].highpass (echoLow[1].lowpass (feedback > 0.0f ? first : 0.0f)));
            l[i] += now.echo * (first + 0.25f * second);
            r[i] += now.echo * (second + 0.25f * first);
        }
    }

    double fs = 48000.0;
    double bpm = 140.0;
    double beats = 0.0;
    EffectSettings now;
    std::array<DriveChannel, 2> driveChannel;
    bool driveRunning = false;
    static constexpr int lofiChunk = 64;
    std::array<Degrade, 2> degrade;
    size_t lofiActive = 0;
    float lofiFade = 1.0f;
    float lofiApplied = -1.0f;
    float gritApplied = -1.0f;
    std::array<Biquad, 2> airShelf;
    float airApplied = 1000.0f;
    std::array<Line, 2> tapeLine;
    std::array<StateVariableFilter, 2> tapeFilter;
    Drift wow;
    Drift slowWow;
    double tapeOffset = 0.0;
    double flutterPhase = 0.0;
    std::array<Line, 2> chorusLine;
    double chorusPhase = 0.0;
    std::array<Line, 2> echoLine;
    std::array<StateVariableFilter, 2> echoLow;
    std::array<StateVariableFilter, 2> echoHigh;
    double echoDelay = 20000.0;
    double echoTarget = 20000.0;
    float echoFade = 1.0f;
    float lastPump = 1.0f;
    int quietSamples = 0;
    bool idle = true;
};
}
