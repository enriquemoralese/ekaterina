#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace ekaterina
{
inline constexpr std::array<double, 4> halfTimeBeats { 1.0, 2.0, 4.0, 8.0 };

/** Plays the first half of every window of the song at half speed, an octave down, in time with the host. */
class HalfTime
{
public:
    void prepare (double sampleRate)
    {
        int wanted = 1024;
        while (wanted < int (longestReach * sampleRate))
            wanted <<= 1;
        if (wanted != size || std::abs (fs - sampleRate) > 0.5)
        {
            fs = sampleRate;
            size = wanted;
            for (auto& line : lines)
                line.reset (static_cast<float*> (std::calloc (size_t (size), sizeof (float))));
        }
        for (size_t i = 0; i < between.size(); ++i)
        {
            const double x = double (i) - 0.5 * double (between.size() - 1);
            const double w = 2.0 * x / double (between.size());
            between[i] = float (std::sin (M_PI * x) / (M_PI * x) * bessel (kaiser * std::sqrt (std::max (0.0, 1.0 - w * w))) / bessel (kaiser));
        }
        float sum = 0.0f;
        for (const float c : between)
            sum += c;
        for (auto& c : between)
            c /= sum;
        reset();
    }

    void reset() noexcept
    {
        active = false;
        fresh = true;
        mixNow = 0.0f;
        fade = 1.0f;
        quiet = 0;
    }

    /** True when nothing it holds can still be heard. */
    bool isIdle() const noexcept { return ! active || double (quiet) > period / step + double (fadeSamples() + 4 * reach); }

    /** Keeps its place in the song while the engine sleeps. */
    void rest (int n, float mix, int length, double beat, double bpm, bool rolling) noexcept
    {
        if (mix <= 0.0f)
        {
            reset();
            return;
        }
        wake (beat);
        follow (length, beat, bpm, rolling);
        mixNow = mix;
        written += n;
        validFrom = written;
        const double end = beat + n * step;
        if (const auto k = windowAt (end); k > window)
        {
            window = k;
            start = written - int64_t (std::ceil ((end - origin - double (k) * period) / step));
            fade = 1.0f;
        }
        expected = end;
        fresh = true;
    }

    void process (float* l, float* r, int n, float mix, int length, double beat, double bpm, bool rolling) noexcept
    {
        if (mix <= 0.0f && mixNow <= 0.0f)
        {
            if (active)
                reset();
            return;
        }
        wake (beat);
        follow (length, beat, bpm, rolling);
        if (! rolling && fresh)
        {
            float loudest = 0.0f;
            for (int i = 0; i < n; ++i)
                loudest = std::max ({ loudest, std::abs (l[i]), std::abs (r[i]) });
            if (loudest > silence)
            {
                origin = beat;
                window = 0;
                begin();
                fresh = false;
            }
        }
        const float mixStep = float (1.0 / (0.01 * fs));
        const float fadeStep = 1.0f / float (fadeSamples());
        for (int i = 0; i < n; ++i)
        {
            const auto at = size_t (written & (size - 1));
            lines[0][at] = l[i];
            lines[1][at] = r[i];
            quiet = std::max (std::abs (l[i]), std::abs (r[i])) < silence ? quiet + 1 : 0;
            if (const auto k = windowAt (beat + i * step); k > window)
            {
                window = k;
                begin();
            }
            float left = read (0, start);
            float right = read (1, start);
            if (fade < 1.0f)
            {
                fade = std::min (1.0f, fade + fadeStep);
                const float in = entering();
                left *= in;
                right *= in;
                for (const auto& old : leaving)
                    if (old.weight > 0.0f)
                    {
                        left += (1.0f - in) * old.weight * read (0, old.start);
                        right += (1.0f - in) * old.weight * read (1, old.start);
                    }
            }
            mixNow = mix > mixNow ? std::min (mix, mixNow + mixStep) : std::max (mix, mixNow - mixStep);
            l[i] += mixNow * (left - l[i]);
            r[i] += mixNow * (right - r[i]);
            ++written;
        }
        expected = beat + n * step;
        if (! rolling && double (quiet) > period / step)
            fresh = true;
    }

private:
    static constexpr int reach = 16;
    static constexpr double longestReach = 6.1;
    static constexpr double kaiser = 8.0;
    static constexpr double jump = 0.02;
    static constexpr float silence = 1.0e-6f;

    struct Leaving
    {
        int64_t start = 0;
        float weight = 0.0f;
    };

    struct Release
    {
        void operator() (float* p) const noexcept { std::free (p); }
    };

    static double bessel (double x) noexcept
    {
        double sum = 1.0;
        double term = 1.0;
        for (int k = 1; k < 24; ++k)
        {
            term *= (0.5 * x / k) * (0.5 * x / k);
            sum += term;
        }
        return sum;
    }

    int fadeSamples() const noexcept { return std::max (1, int (0.006 * fs)); }
    int64_t windowAt (double beat) const noexcept { return int64_t (std::floor ((beat - origin) / period + 1.0e-9)); }

    void wake (double beat) noexcept
    {
        if (active)
            return;
        active = true;
        validFrom = written;
        start = written;
        fade = 1.0f;
        expected = beat;
        period = 0.0;
        quiet = int64_t (longestReach * fs) * 4;
    }

    float entering() const noexcept { return fade * fade * (3.0f - 2.0f * fade); }

    /** Starts a new window from whatever is sounding, even in the middle of another crossfade. */
    void begin() noexcept
    {
        const float in = entering();
        auto* quietest = leaving.data();
        for (auto& old : leaving)
        {
            old.weight *= 1.0f - in;
            if (old.weight < quietest->weight)
                quietest = &old;
        }
        *quietest = { start, in + quietest->weight };
        start = written;
        fade = 0.0f;
    }

    void follow (int length, double beat, double bpm, bool rolling) noexcept
    {
        const double wanted = halfTimeBeats[size_t (std::clamp (length, 0, int (halfTimeBeats.size()) - 1))];
        step = bpm / 60.0 / fs;
        if (std::abs (wanted - period) < 0.5 && rolling == wasRolling && std::abs (beat - expected) < jump)
            return;
        const bool first = period <= 0.0;
        period = wanted;
        origin = rolling ? 0.0 : beat;
        wasRolling = rolling;
        window = windowAt (beat);
        if (! first)
            begin();
    }

    float sample (size_t channel, int64_t at) const noexcept { return at < validFrom || at > written ? 0.0f : lines[channel][size_t (at & (size - 1))]; }

    /** One output step is half an input step, so every other value falls exactly between two samples. */
    float read (size_t channel, int64_t from) const noexcept
    {
        const int64_t twice = from + written - 2 * reach;
        const int64_t whole = twice >> 1;
        if ((twice & 1) == 0)
            return sample (channel, whole);
        float sum = 0.0f;
        for (int k = 0; k < 2 * reach; ++k)
            sum += between[size_t (k)] * sample (channel, whole - reach + 1 + k);
        return sum;
    }

    double fs = 0.0;
    int size = 0;
    std::array<std::unique_ptr<float[], Release>, 2> lines;
    std::array<float, 2 * reach> between {};
    int64_t written = 0;
    int64_t validFrom = 0;
    int64_t start = 0;
    std::array<Leaving, 4> leaving {};
    int64_t window = 0;
    int64_t quiet = 0;
    double period = 0.0;
    double step = 1.0;
    double origin = 0.0;
    double expected = 0.0;
    float fade = 1.0f;
    float mixNow = 0.0f;
    bool active = false;
    bool fresh = true;
    bool wasRolling = false;
};
}
