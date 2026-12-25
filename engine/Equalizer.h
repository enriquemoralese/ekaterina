#pragma once

#include "Modulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

namespace ekaterina
{
enum class EqShape { lowCut, lowShelf, bell, highShelf, highCut };

constexpr EqShape eqShape (size_t band) noexcept
{
    return band == 0 ? EqShape::lowCut : band == 1 ? EqShape::lowShelf : band < 6 ? EqShape::bell : band == 6 ? EqShape::highShelf : EqShape::highCut;
}

constexpr bool isCut (EqShape shape) noexcept { return shape == EqShape::lowCut || shape == EqShape::highCut; }

/** The gain knobs go in decibels down to here. The rest of their way falls faster and faster, until the last step is silence. */
constexpr float eqStraight = -24.0f;
constexpr float eqReach = 30.0f;
constexpr double eqSilence = -140.0;

/** From where a gain knob stands to the decibels it gives. */
constexpr double eqDecibels (double knob) noexcept
{
    const double start = double (eqStraight);
    const double way = double (eqReach) + start;
    const double past = start - knob;
    return past <= 0.0 ? knob : past >= way ? eqSilence : std::max (eqSilence, start - past * way / (way - past));
}

constexpr double eqKnob (double decibels) noexcept
{
    const double start = double (eqStraight);
    const double way = double (eqReach) + start;
    const double past = start - decibels;
    return past <= 0.0 ? decibels : decibels <= eqSilence ? -double (eqReach) : start - past * way / (past + way);
}

struct EqBand
{
    bool on = false;
    float frequency = 1000.0f;
    /** Where its knob stands: eqDecibels says what it does. */
    float gain = 0.0f;
    float q = 0.7071f;
    /** Pairs of poles of a cut: 1 is 12 dB per octave, 4 is 48. */
    int steps = 1;
};

struct EqSettings
{
    bool on = false;
    float level = 0.0f;
    std::array<EqBand, eqBandCount> bands {};
};

/** Reads the settings from wherever the knobs live: read (offset from Extra::eq). */
template <typename Read>
EqSettings eqSettings (Read&& read)
{
    constexpr size_t first = size_t (Extra::eqBands) - size_t (Extra::eq);
    EqSettings s;
    s.on = read (size_t (0)) > 0.5f;
    s.level = read (size_t (Extra::eqLevel) - size_t (Extra::eq));
    for (size_t b = 0; b < eqBandCount; ++b)
    {
        auto& band = s.bands[b];
        const size_t at = first + 4 * b;
        band.on = read (at) > 0.5f;
        band.frequency = read (at + 1);
        const float third = read (at + 2);
        if (isCut (eqShape (b)))
            band.steps = 1 + int (std::lround (third));
        else
            band.gain = third;
        band.q = read (at + 3);
    }
    return s;
}

/** One second-order filter that follows its analog model up to the top of the spectrum, where the usual digital ones bend. */
struct EqFilter
{
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;

    /** The filter it copies. Beyond a point a deeper cut stops taking more of its neighbours with it. */
    struct Analog
    {
        static constexpr double bellKeeps = -12.0;

        Analog (EqShape shape, double gainDb, double q) noexcept
        {
            const double whole = std::pow (10.0, gainDb / 20.0);
            const double poles = std::pow (10.0, std::max (gainDb, shape == EqShape::bell ? bellKeeps : double (eqStraight)) / 40.0);
            const double zeros = whole / poles;
            switch (shape)
            {
                case EqShape::lowCut: n2 = 1.0; d1 = 1.0 / q; break;
                case EqShape::highCut: n0 = 1.0; d1 = 1.0 / q; break;
                case EqShape::bell: n2 = n0 = 1.0; n1 = zeros / q; d1 = 1.0 / (poles * q); break;
                case EqShape::lowShelf: n2 = 1.0; n1 = std::sqrt (zeros) / q; n0 = zeros; d1 = 1.0 / (std::sqrt (poles) * q); d0 = 1.0 / poles; break;
                case EqShape::highShelf: n2 = zeros; n1 = std::sqrt (zeros) / q; n0 = 1.0; d2 = 1.0 / poles; d1 = 1.0 / (std::sqrt (poles) * q); break;
            }
        }

        Analog inverse() const noexcept
        {
            auto other = *this;
            std::swap (other.n2, other.d2);
            std::swap (other.n1, other.d1);
            std::swap (other.n0, other.d0);
            return other;
        }

        double power (double ratio) const noexcept
        {
            const double r2 = ratio * ratio;
            const auto part = [r2] (double c2, double c1, double c0) { return (c0 - c2 * r2) * (c0 - c2 * r2) + c1 * c1 * r2; };
            return part (n2, n1, n0) / part (d2, d1, d0);
        }

        double n2 = 0.0;
        double n1 = 0.0;
        double n0 = 0.0;
        double d2 = 1.0;
        double d1 = 1.0;
        double d0 = 1.0;
    };

    static EqFilter of (EqShape shape, double frequency, double gainDb, double q, double sampleRate) noexcept
    {
        const Analog analog (shape, gainDb, q);
        if (isCut (shape) || (shape == EqShape::highShelf ? gainDb < 0.0 : gainDb >= 0.0))
            return matched (analog, shape, frequency, sampleRate);
        return matched (analog.inverse(), shape, frequency, sampleRate).inverse();
    }

    EqFilter inverse() const noexcept { return { 1.0 / b0, a1 / b0, a2 / b0, b1 / b0, b2 / b0 }; }

    /** Keeps the poles of the analog filter and its height at three places: the bottom, its own frequency and the top. */
    static EqFilter matched (const Analog& analog, EqShape shape, double frequency, double sampleRate) noexcept
    {
        const double w = 2.0 * M_PI * std::min (frequency, 0.47 * sampleRate) / sampleRate;
        const double natural = std::min (std::sqrt (analog.d0 / analog.d2) * w, 0.97 * M_PI);
        const double damping = 0.5 * analog.d1 / std::sqrt (analog.d0 * analog.d2);
        const double turn = std::sqrt (std::abs (1.0 - damping * damping)) * natural;
        EqFilter f;
        f.a1 = damping < 1.0 ? -2.0 * std::exp (-damping * natural) * std::cos (turn) : -(std::exp (turn - damping * natural) + std::exp (-turn - damping * natural));
        f.a2 = std::exp (-2.0 * damping * natural);

        const auto weight = [&f] (double at)
        {
            const double real = (1.0 + f.a2) * std::cos (at) + f.a1;
            const double imaginary = (1.0 - f.a2) * std::sin (at);
            return real * real + imaginary * imaginary;
        };
        const double p1 = std::sin (0.5 * w) * std::sin (0.5 * w);
        const double p0 = 1.0 - p1;
        const double here = analog.power (1.0) * weight (w);
        if (shape == EqShape::lowCut)
        {
            f.b0 = f.b2 = std::sqrt (here) / (4.0 * p1);
            f.b1 = -2.0 * f.b0;
            return f;
        }
        const double low = analog.power (0.0) * weight (0.0);
        const double high = analog.power (M_PI / w) * weight (M_PI);
        const double middle = (here - low * p0 - high * p1) / (4.0 * p0 * p1);
        const double sum = 0.5 * (std::sqrt (low) + std::sqrt (high));
        f.b0 = 0.5 * (sum + std::sqrt (std::max (0.0, sum * sum + middle)));
        f.b1 = 0.5 * (std::sqrt (low) - std::sqrt (high));
        f.b2 = sum - f.b0;
        return f;
    }

    double power (double frequency, double sampleRate) const noexcept
    {
        const auto z = std::polar (1.0, -2.0 * M_PI * frequency / sampleRate);
        return std::norm (b0 + z * (b1 + z * b2)) / std::norm (1.0 + z * (a1 + z * a2));
    }
};

/** What each filter of the chain has to be for some settings. The engine and the picture both read it here. */
struct EqPlan
{
    static constexpr size_t cutSteps = 4;
    static constexpr size_t sections = 2 * cutSteps + eqBandCount - 2;

    struct Section
    {
        EqShape shape = EqShape::bell;
        double frequency = 1000.0;
        double gain = 0.0;
        double q = 0.7071;
        double mix = 1.0;

        bool isFlat() const noexcept { return isCut (shape) ? mix == 0.0 : gain == 0.0; }
    };

    explicit EqPlan (const EqSettings& settings) noexcept
    {
        size_t next = 0;
        for (size_t b = 0; b < eqBandCount; ++b)
        {
            const auto& band = settings.bands[b];
            const auto shape = eqShape (b);
            const size_t used = size_t (std::clamp (band.steps, 1, int (cutSteps)));
            for (size_t k = 0; k < (isCut (shape) ? cutSteps : 1); ++k)
            {
                auto& s = all[next++];
                s.shape = shape;
                s.frequency = double (band.frequency);
                s.q = double (band.q);
                s.gain = isCut (shape) || ! band.on ? 0.0 : double (band.gain);
                if (! isCut (shape))
                    continue;
                s.mix = band.on && k < used ? 1.0 : 0.0;
                s.q = k < used ? 0.5 / std::cos (M_PI * double (2 * k + 1) / double (4 * used)) : 0.7071;
                if (k + 1 == used)
                    s.q *= std::sqrt (2.0) * double (band.q);
            }
        }
    }

    std::array<Section, sections> all {};
};

/** The curve that is heard, for drawing it. */
class EqCurve
{
public:
    EqCurve (const EqSettings& settings, double sampleRate) noexcept : fs (sampleRate), level (double (settings.level))
    {
        for (const auto& s : EqPlan (settings).all)
            if (! s.isFlat())
                filters[count++] = EqFilter::of (s.shape, s.frequency, eqDecibels (s.gain), s.q, fs);
    }

    double decibels (double frequency) const noexcept
    {
        double power = 1.0;
        for (size_t i = 0; i < count; ++i)
            power *= filters[i].power (std::min (frequency, 0.5 * fs), fs);
        return level + 10.0 * std::log10 (std::max (power, 1.0e-30));
    }

private:
    std::array<EqFilter, EqPlan::sections> filters {};
    size_t count = 0;
    double fs;
    double level;
};

/** Eight bands without added delay. Off or flat it returns the sound untouched, and a filter that does nothing is not computed. */
class Equalizer
{
public:
    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        reset();
    }

    /** The next sound starts with the settings already in place. */
    void reset() noexcept
    {
        fresh = true;
        ringing = 0.0;
    }

    bool isIdle() const noexcept { return ringing < 1.0e-6; }

    void process (float* left, float* right, int numSamples, const EqSettings& settings) noexcept
    {
        if (! settings.on && (fresh || power == 0.0))
        {
            power = 0.0;
            ringing = 0.0;
            fresh = false;
            return;
        }
        const EqPlan plan (settings);
        for (int done = 0; done < numSamples; done += slice)
            render (left + done, right + done, std::min (slice, numSamples - done), plan, settings);
    }

private:
    static constexpr int slice = 32;
    static constexpr double glideSeconds = 0.012;
    static constexpr double fadeSeconds = 0.01;

    typedef double Pair __attribute__ ((vector_size (16)));

    struct Shape
    {
        double g = 0.0;
        double k = 0.0;
        double m0 = 1.0;
        double m1 = 0.0;
        double m2 = 0.0;
        double mix = 1.0;
    };

    struct Section
    {
        EqPlan::Section now;
        Shape shape;
        Pair s1 { 0.0, 0.0 };
        Pair s2 { 0.0, 0.0 };
        bool running = false;
    };

    static Shape shapeOf (const EqPlan::Section& s, double sampleRate) noexcept
    {
        const auto f = EqFilter::of (s.shape, s.frequency, eqDecibels (s.gain), s.q, sampleRate);
        const double d0 = 1.0 + f.a1 + f.a2;
        const double d2 = 1.0 - f.a1 + f.a2;
        const double across = std::sqrt (d0 * d2);
        Shape out;
        out.g = std::sqrt (d0 / d2);
        out.k = 2.0 * (1.0 - f.a2) / across;
        out.m0 = (f.b0 - f.b1 + f.b2) / d2;
        out.m1 = 2.0 * (f.b0 - f.b2) / across - out.m0 * out.k;
        out.m2 = (f.b0 + f.b1 + f.b2) / d0 - out.m0;
        out.mix = s.mix;
        return out;
    }

    static bool approach (double& now, double target, double amount, double close) noexcept
    {
        if (std::abs (now - target) <= 0.0)
            return false;
        now += amount * (target - now);
        if (std::abs (now - target) < close)
            now = target;
        return true;
    }

    /** Moves a filter towards its target. True while it is on its way. */
    static bool follow (Section& s, const EqPlan::Section& target, double amount) noexcept
    {
        const auto ratio = [amount] (double& now, double to)
        {
            if (std::abs (now - to) <= 0.0)
                return false;
            now *= std::pow (to / now, amount);
            if (std::abs (now / to - 1.0) < 1.0e-4)
                now = to;
            return true;
        };
        bool moving = ratio (s.now.frequency, target.frequency);
        moving = ratio (s.now.q, target.q) || moving;
        moving = approach (s.now.gain, target.gain, amount, 1.0e-3) || moving;
        return approach (s.now.mix, target.mix, amount, 1.0e-3) || moving;
    }

    void render (float* left, float* right, int n, const EqPlan& plan, const EqSettings& settings) noexcept
    {
        const double amount = 1.0 - std::exp (-double (n) / (glideSeconds * fs));
        const double goal = settings.on ? 1.0 : 0.0;
        const double wantedLevel = std::pow (10.0, double (settings.level) / 20.0);
        if (fresh || power == 0.0)
        {
            for (size_t i = 0; i < sections.size(); ++i)
            {
                sections[i] = {};
                sections[i].now = plan.all[i];
            }
            level = wantedLevel;
            power = fresh ? goal : 0.0;
            fresh = false;
        }

        std::array<Pair, slice> x;
        for (int i = 0; i < n; ++i)
            x[size_t (i)] = Pair { double (left[i]), double (right[i]) };
        const auto dry = x;
        bool heard = false;
        double most = 0.0;
        for (size_t i = 0; i < sections.size(); ++i)
        {
            auto& s = sections[i];
            const auto& target = plan.all[i];
            if (s.now.isFlat() && target.isFlat())
            {
                s.now = target;
                s.running = false;
                continue;
            }
            if (! s.running)
            {
                const auto start = s.now;
                s.now = target;
                s.now.gain = start.gain;
                s.now.mix = start.mix;
                s.s1 = s.s2 = Pair { 0.0, 0.0 };
                s.shape = shapeOf (s.now, fs);
                s.running = true;
            }
            heard = true;
            if (follow (s, target, amount))
                glide (s, x, n);
            else
                hold (s, x, n);
            most = std::max ({ most, std::abs (s.s1[0]), std::abs (s.s1[1]), std::abs (s.s2[0]), std::abs (s.s2[1]) });
            if (! std::isfinite (s.s1[0] + s.s1[1] + s.s2[0] + s.s2[1]))
                s.s1 = s.s2 = Pair { 0.0, 0.0 };
        }
        ringing = std::isfinite (most) ? most : 0.0;

        const double from = level;
        approach (level, wantedLevel, amount, 1.0e-6);
        if (! heard && from == 1.0 && level == 1.0)
        {
            power = goal;
            return;
        }
        const double step = 1.0 / (fadeSeconds * fs);
        for (int i = 0; i < n; ++i)
        {
            power = goal > power ? std::min (goal, power + step) : std::max (goal, power - step);
            const double gain = from + (level - from) * double (i + 1) / double (n);
            const double wet = power * power * (3.0 - 2.0 * power);
            const Pair y = dry[size_t (i)] + wet * (gain * x[size_t (i)] - dry[size_t (i)]);
            left[i] = float (y[0]);
            right[i] = float (y[1]);
        }
    }

    static void hold (Section& s, std::array<Pair, slice>& x, int n) noexcept
    {
        const auto c = s.shape;
        const double a1 = 1.0 / (1.0 + c.g * (c.g + c.k));
        const double a2 = c.g * a1;
        const double a3 = c.g * a2;
        const double keep = 1.0 + c.mix * (c.m0 - 1.0);
        const double m1 = c.mix * c.m1;
        const double m2 = c.mix * c.m2;
        auto s1 = s.s1;
        auto s2 = s.s2;
        for (int i = 0; i < n; ++i)
        {
            auto& in = x[size_t (i)];
            const Pair v3 = in - s2;
            const Pair v1 = a1 * s1 + a2 * v3;
            const Pair v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0 * v1 - s1;
            s2 = 2.0 * v2 - s2;
            in = keep * in + m1 * v1 + m2 * v2;
        }
        s.s1 = s1;
        s.s2 = s2;
    }

    /** A narrow filter stores much more than a wide one. As it widens it lets go of the difference, which would come out as a thump. */
    void glide (Section& s, std::array<Pair, slice>& x, int n) const noexcept
    {
        const auto from = s.shape;
        const auto to = shapeOf (s.now, fs);
        double before = from.k;
        for (int i = 0; i < n; ++i)
        {
            const double t = double (i + 1) / double (n);
            const auto between = [t] (double a, double b) { return a + t * (b - a); };
            const double g = between (from.g, to.g);
            const double k = between (from.k, to.k);
            const double a1 = 1.0 / (1.0 + g * (g + k));
            const double a2 = g * a1;
            const double a3 = g * a2;
            auto& in = x[size_t (i)];
            const double kept = std::min (1.0, before / k);
            before = k;
            s.s1 = kept * s.s1;
            s.s2 = in + kept * (s.s2 - in);
            const Pair v3 = in - s.s2;
            const Pair v1 = a1 * s.s1 + a2 * v3;
            const Pair v2 = s.s2 + a2 * s.s1 + a3 * v3;
            s.s1 = 2.0 * v1 - s.s1;
            s.s2 = 2.0 * v2 - s.s2;
            const Pair wet = between (from.m0, to.m0) * in + between (from.m1, to.m1) * v1 + between (from.m2, to.m2) * v2;
            in += between (from.mix, to.mix) * (wet - in);
        }
        s.shape = to;
    }

    std::array<Section, EqPlan::sections> sections {};
    double fs = 48000.0;
    double level = 1.0;
    double power = 0.0;
    double ringing = 0.0;
    bool fresh = true;
};
}
