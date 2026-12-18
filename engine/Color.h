#pragma once

#include "Patch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>

namespace ekaterina
{
struct DoubleBiquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double s1 = 0.0, s2 = 0.0;

    inline double process (double x) noexcept
    {
        const double y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }

    void reset() noexcept
    {
        s1 = 0.0;
        s2 = 0.0;
    }
};

class EllipticLowpass
{
public:
    static constexpr int sections = 5;

    void setup (double passbandHz, double sampleRate) noexcept
    {
        static constexpr std::array<double, sections> zeros { 5.877338, 2.14222186, 1.49580699, 1.28152367, 1.20823946 };
        static constexpr std::array<std::complex<double>, sections> poles { {
            { -0.33716394, 0.22467182 },
            { -0.25022918, 0.60244685 },
            { -0.14755205, 0.83974946 },
            { -0.07150623, 0.96199336 },
            { -0.02081026, 1.01153046 },
        } };
        const double k = std::tan (M_PI * std::clamp (passbandHz, 10.0, 0.49 * sampleRate) / sampleRate);
        const double k2 = k * k;
        for (int i = 0; i < sections; ++i)
        {
            const double w2 = zeros[size_t (i)] * zeros[size_t (i)];
            const double a = -2.0 * poles[size_t (i)].real();
            const double b = std::norm (poles[size_t (i)]);
            const double d0 = 1.0 + a * k + b * k2;
            const double scale = b / w2 / d0;
            auto& s = stage[size_t (i)];
            s.b0 = (1.0 + w2 * k2) * scale;
            s.b1 = (-2.0 + 2.0 * w2 * k2) * scale;
            s.b2 = s.b0;
            s.a1 = (-2.0 + 2.0 * b * k2) / d0;
            s.a2 = (1.0 - a * k + b * k2) / d0;
        }
    }

    inline double process (double x) noexcept
    {
        for (auto& s : stage)
            x = s.process (x);
        return x;
    }

    void reset() noexcept
    {
        for (auto& s : stage)
            s.reset();
    }

private:
    std::array<DoubleBiquad, sections> stage {};
};

inline double logCosh (double x) noexcept
{
    const double a = std::abs (x);
    return a + std::log1p (std::exp (-2.0 * a)) - M_LN2;
}

class SoftClipper
{
public:
    void setBias (double newBias) noexcept
    {
        bias = newBias;
        biasTanh = std::tanh (bias);
    }

    inline double process (double x) noexcept
    {
        const double integral = antiderivative (x);
        const double dx = x - previous;
        const double y = std::abs (dx) < 1.0e-5 ? shape (0.5 * (x + previous)) : (integral - previousIntegral) / dx;
        previous = x;
        previousIntegral = integral;
        return y;
    }

    void reset() noexcept
    {
        previous = 0.0;
        previousIntegral = antiderivative (0.0);
    }

private:
    inline double shape (double x) const noexcept { return std::tanh (x + bias) - biasTanh; }
    inline double antiderivative (double x) const noexcept { return logCosh (x + bias) - x * biasTanh; }

    double bias = 0.0;
    double biasTanh = 0.0;
    double previous = 0.0;
    double previousIntegral = 0.0;
};

class Oversampler
{
public:
    static constexpr int factor = 4;

    void setup (double sampleRate) noexcept
    {
        up1.setup (0.44 * sampleRate, 2.0 * sampleRate);
        down1.setup (0.44 * sampleRate, 2.0 * sampleRate);
        up2.setup (0.44 * sampleRate, 4.0 * sampleRate);
        down2.setup (0.44 * sampleRate, 4.0 * sampleRate);
    }

    template <typename Function>
    inline double process (double x, Function&& f) noexcept
    {
        down1.process (inner (up1.process (2.0 * x), f));
        return down1.process (inner (up1.process (0.0), f));
    }

    void reset() noexcept
    {
        up1.reset();
        down1.reset();
        up2.reset();
        down2.reset();
    }

private:
    template <typename Function>
    inline double inner (double x, Function& f) noexcept
    {
        down2.process (f (up2.process (2.0 * x)));
        return down2.process (f (up2.process (0.0)));
    }

    EllipticLowpass up1;
    EllipticLowpass down1;
    EllipticLowpass up2;
    EllipticLowpass down2;
};

class Degrade
{
public:
    static bool enabled (const Patch::Degrade& d) noexcept
    {
        return d.rateHz > 0.0f || d.bits > 0.0f || d.driveDb > 0.0f || d.noise > 0.0f;
    }

    void configure (const Patch::Degrade& d, double sampleRate) noexcept
    {
        fs = sampleRate;
        settings = d;
        const double smooth = std::clamp (double (d.smooth), 0.0, 1.0);
        const bool lowered = d.rateHz > 0.0f && d.rateHz < 0.98 * fs;
        holding = lowered && smooth < 0.999;
        const double rate = lowered ? double (d.rateHz) : fs;
        step = rate / fs;
        const double tight = 0.40 * rate;
        const double open = 0.45 * fs;
        const double cutoff = std::exp (std::log (open) + smooth * (std::log (tight) - std::log (open)));
        filtering = lowered || d.noise > 0.0f || d.bits > 0.0f;
        drive = d.driveDb > 0.0f ? std::pow (10.0, d.driveDb / 20.0) : 0.0;
        quantum = d.bits > 0.0f ? std::pow (2.0, 1.0 - std::clamp (double (d.bits), 2.0, 24.0)) : 0.0;
        output = std::pow (10.0, (d.levelDb + d.makeupDb) / 20.0);
        followerAttack = std::exp (-1.0 / (0.001 * fs));
        followerRelease = std::exp (-1.0 / (0.05 * fs));
        for (auto& c : channel)
        {
            c.before.setup (lowered ? cutoff : open, fs);
            c.after.setup (lowered ? cutoff : open, fs);
            c.oversampler.setup (fs);
            c.clipper.setBias (0.0);
        }
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : channel)
        {
            c.before.reset();
            c.after.reset();
            c.oversampler.reset();
            c.clipper.reset();
            c.history = {};
            c.held = 0.0;
            c.envelope = 0.0;
        }
        phase = 0.0;
    }

    void process (float* left, float* right, int numSamples) noexcept
    {
        float* data[2] = { left, right };
        for (int i = 0; i < numSamples; ++i)
        {
            const double next = phase + step;
            const bool crossing = holding && next >= 1.0;
            const double fraction = crossing ? (1.0 - phase) / step : 0.0;
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& c = channel[size_t (ch)];
                double x = data[ch][i];
                if (drive > 0.0)
                    x = c.oversampler.process (x, [this, &c] (double v) { return c.clipper.process (drive * v) / drive; });
                const double level = std::abs (x);
                c.envelope = level + (c.envelope - level) * (level > c.envelope ? followerAttack : followerRelease);
                if (filtering)
                    x = c.before.process (x);
                if (holding)
                {
                    c.history = { c.history[1], c.history[2], c.history[3], x };
                    if (crossing)
                    {
                        const double fresh = quantize (cubic (c.history, fraction), c.envelope);
                        x = fraction * c.held + (1.0 - fraction) * fresh;
                        c.held = fresh;
                    }
                    else
                        x = c.held;
                }
                else if (quantum > 0.0)
                    x = quantize (x, c.envelope);
                if (settings.noise > 0.0f)
                    x += settings.noise * c.envelope * white();
                if (filtering)
                    x = c.after.process (x);
                data[ch][i] = float (x * output);
            }
            phase = crossing ? next - 1.0 : next;
        }
    }

private:
    struct Channel
    {
        EllipticLowpass before;
        EllipticLowpass after;
        Oversampler oversampler;
        SoftClipper clipper;
        std::array<double, 4> history {};
        double held = 0.0;
        double envelope = 0.0;
    };

    static inline double cubic (const std::array<double, 4>& y, double t) noexcept
    {
        const double c1 = 0.5 * (y[2] - y[0]);
        const double c2 = y[0] - 2.5 * y[1] + 2.0 * y[2] - 0.5 * y[3];
        const double c3 = 0.5 * (y[3] - y[0]) + 1.5 * (y[1] - y[2]);
        return ((c3 * t + c2) * t + c1) * t + y[1];
    }

    inline double white() noexcept
    {
        seed = seed * 1664525u + 1013904223u;
        return double (int32_t (seed)) / 2147483648.0;
    }

    inline double quantize (double x, double envelope) noexcept
    {
        if (quantum <= 0.0)
            return x;
        const double dither = settings.dither > 0.5f && envelope > quantum ? 0.5 * quantum * (white() + white()) : 0.0;
        return quantum * std::floor ((x + dither) / quantum + 0.5);
    }

    Patch::Degrade settings;
    std::array<Channel, 2> channel {};
    double fs = 48000.0;
    double step = 1.0;
    double phase = 0.0;
    double drive = 0.0;
    double quantum = 0.0;
    double output = 1.0;
    double followerAttack = 0.0;
    double followerRelease = 0.0;
    bool holding = false;
    bool filtering = false;
    uint32_t seed = 0x2545f491u;
};

class Amp
{
public:
    static bool enabled (const Patch::Amp& a) noexcept { return a.on > 0.5f; }

    void configure (const Patch::Amp& a, double sampleRate) noexcept
    {
        fs = sampleRate;
        settings = a;
        pre = std::pow (10.0, a.preDb / 20.0);
        drive = std::pow (10.0, a.driveDb / 20.0);
        output = std::pow (10.0, (a.levelDb + a.makeupDb) / 20.0);
        const double cabinet = std::clamp (double (a.cabinet), 0.0, 1.0);
        const auto between = [cabinet] (double off, double on) { return std::exp (std::log (off) + cabinet * (std::log (on) - std::log (off))); };
        const double fs2 = Oversampler::factor * fs;
        sagAttack = std::exp (-1.0 / (0.01 * fs2));
        sagRelease = std::exp (-1.0 / (0.15 * fs2));
        for (auto& c : channel)
        {
            setShelf (c.low, false, 120.0, a.lowDb);
            setPeak (c.mid, 800.0, a.midDb, 0.8);
            setShelf (c.high, true, 3000.0, a.highDb);
            c.stage1.setBias (0.35);
            c.stage2.setBias (0.0);
            c.coupling = 1.0 - std::exp (-2.0 * M_PI * 9000.0 / fs2);
            c.oversampler.setup (fs);
            setHighpass (c.cabHigh, between (20.0, 70.0), 0.707);
            setPeak (c.cabPeak, 2200.0, 2.0 * cabinet, 0.9);
            setLowpass (c.cabLow1, between (19000.0, 5500.0), 0.5412);
            setLowpass (c.cabLow2, between (19000.0, 5500.0), 1.3066);
            setShelf (c.postLow, false, 100.0, a.postLowDb);
            setShelf (c.postHigh, true, 4000.0, a.postHighDb);
            setHighpass (c.dcBlock, 12.0, 0.707);
        }
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : channel)
        {
            for (auto* b : { &c.low, &c.mid, &c.high, &c.cabHigh, &c.cabPeak, &c.cabLow1, &c.cabLow2, &c.postLow, &c.postHigh, &c.dcBlock })
                b->reset();
            c.stage1.reset();
            c.stage2.reset();
            c.oversampler.reset();
            c.couplingState = 0.0;
            c.sag = 0.0;
        }
    }

    void process (float* left, float* right, int numSamples) noexcept
    {
        float* data[2] = { left, right };
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& c = channel[size_t (ch)];
            float* d = data[ch];
            for (int i = 0; i < numSamples; ++i)
            {
                double x = c.high.process (c.mid.process (c.low.process (double (d[i]))));
                x = c.oversampler.process (x, [this, &c] (double v) { return core (c, v); });
                x = c.dcBlock.process (x);
                x = c.cabLow2.process (c.cabLow1.process (c.cabPeak.process (c.cabHigh.process (x))));
                x = c.postHigh.process (c.postLow.process (x));
                d[i] = float (x * output);
            }
        }
    }

private:
    struct Channel
    {
        DoubleBiquad low, mid, high;
        SoftClipper stage1, stage2;
        Oversampler oversampler;
        double coupling = 0.0;
        double couplingState = 0.0;
        double sag = 0.0;
        DoubleBiquad cabHigh, cabPeak, cabLow1, cabLow2, postLow, postHigh, dcBlock;
    };

    inline double core (Channel& c, double v) noexcept
    {
        double y = c.stage1.process (pre * v);
        c.couplingState += c.coupling * (y - c.couplingState);
        y = c.couplingState;
        const double level = std::abs (y);
        c.sag = level + (c.sag - level) * (level > c.sag ? sagAttack : sagRelease);
        const double g = drive / (1.0 + settings.sag * c.sag);
        return c.stage2.process (g * y);
    }

    void setShelf (DoubleBiquad& b, bool high, double hz, double gainDb) const noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * hz / fs;
        const double cw = std::cos (w);
        const double alpha = std::sin (w) / 2.0 * std::sqrt (2.0);
        const double r = 2.0 * std::sqrt (A) * alpha;
        double b0, b1, b2, a0, a1, a2;
        if (high)
        {
            b0 = A * ((A + 1) + (A - 1) * cw + r);
            b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - r);
            a0 = (A + 1) - (A - 1) * cw + r;
            a1 = 2 * ((A - 1) - (A + 1) * cw);
            a2 = (A + 1) - (A - 1) * cw - r;
        }
        else
        {
            b0 = A * ((A + 1) - (A - 1) * cw + r);
            b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - r);
            a0 = (A + 1) + (A - 1) * cw + r;
            a1 = -2 * ((A - 1) + (A + 1) * cw);
            a2 = (A + 1) + (A - 1) * cw - r;
        }
        assign (b, b0, b1, b2, a0, a1, a2);
    }

    void setPeak (DoubleBiquad& b, double hz, double gainDb, double q) const noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * M_PI * hz / fs;
        const double alpha = std::sin (w) / (2.0 * q);
        const double cw = std::cos (w);
        assign (b, 1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A);
    }

    void setLowpass (DoubleBiquad& b, double hz, double q) const noexcept
    {
        const double w = 2.0 * M_PI * std::min (hz, 0.45 * fs) / fs;
        const double alpha = std::sin (w) / (2.0 * q);
        const double cw = std::cos (w);
        assign (b, (1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    }

    void setHighpass (DoubleBiquad& b, double hz, double q) const noexcept
    {
        const double w = 2.0 * M_PI * hz / fs;
        const double alpha = std::sin (w) / (2.0 * q);
        const double cw = std::cos (w);
        assign (b, (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    }

    static void assign (DoubleBiquad& b, double b0, double b1, double b2, double a0, double a1, double a2) noexcept
    {
        b.b0 = b0 / a0;
        b.b1 = b1 / a0;
        b.b2 = b2 / a0;
        b.a1 = a1 / a0;
        b.a2 = a2 / a0;
    }

    Patch::Amp settings;
    std::array<Channel, 2> channel {};
    double fs = 48000.0;
    double pre = 1.0;
    double drive = 1.0;
    double output = 1.0;
    double sagAttack = 0.0;
    double sagRelease = 0.0;
};
}

namespace ekaterina
{
inline double colorGainDb (Patch& patch, double sampleRate) noexcept
{
    const int settle = int (0.05 * sampleRate);
    const int total = settle + int (0.25 * sampleRate);
    std::array<float, 256> l {};
    std::array<float, 256> r {};
    Degrade degrade;
    Amp amp;
    const bool useDegrade = Degrade::enabled (patch.degrade);
    const bool useAmp = Amp::enabled (patch.amp);
    if (useDegrade)
        degrade.configure (patch.degrade, sampleRate);
    if (useAmp)
        amp.configure (patch.amp, sampleRate);
    const double amplitude = std::pow (10.0, -18.0 / 20.0) * std::sqrt (2.0) / std::sqrt (3.0);
    double inEnergy = 0.0;
    double outEnergy = 0.0;
    for (int start = 0; start < total; start += int (l.size()))
    {
        const int n = std::min (int (l.size()), total - start);
        for (int i = 0; i < n; ++i)
        {
            const double t = double (start + i) / sampleRate;
            const double x = amplitude * (std::sin (2.0 * M_PI * 220.0 * t) + std::sin (2.0 * M_PI * 329.63 * t) + std::sin (2.0 * M_PI * 554.37 * t));
            l[size_t (i)] = float (x);
            r[size_t (i)] = float (x);
            if (start + i >= settle)
                inEnergy += x * x;
        }
        if (useDegrade)
            degrade.process (l.data(), r.data(), n);
        if (useAmp)
            amp.process (l.data(), r.data(), n);
        for (int i = 0; i < n; ++i)
            if (start + i >= settle)
                outEnergy += double (l[size_t (i)]) * double (l[size_t (i)]);
    }
    return outEnergy > 0.0 ? 10.0 * std::log10 (inEnergy / outEnergy) : 0.0;
}

inline void calibrateColor (Patch& patch, double sampleRate = 48000.0) noexcept
{
    patch.degrade.makeupDb = 0.0f;
    patch.amp.makeupDb = 0.0f;
    if (Amp::enabled (patch.amp))
    {
        Patch ampOnly = patch;
        ampOnly.degrade = {};
        ampOnly.amp.levelDb = 0.0f;
        patch.amp.makeupDb = float (colorGainDb (ampOnly, sampleRate));
    }
    if (Degrade::enabled (patch.degrade) && patch.degrade.driveDb > 0.0f)
    {
        Patch degradeOnly = patch;
        degradeOnly.amp = {};
        degradeOnly.degrade.levelDb = 0.0f;
        patch.degrade.makeupDb = float (colorGainDb (degradeOnly, sampleRate));
    }
}
}
