#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <vector>

namespace ekaterina
{
/** A corner of a drawn wave. The bend curves the line that leaves it, from -1 to 1. */
struct WavePoint
{
    float x = 0.0f;
    float y = 0.0f;
    float bend = 0.0f;
    bool operator== (const WavePoint& other) const noexcept
    {
        constexpr std::equal_to<float> same;
        return same (x, other.x) && same (y, other.y) && same (bend, other.bend);
    }
};

/** One cycle drawn by hand over one of the four fixed shapes. Without points there is no drawing. */
struct Drawing
{
    static constexpr int largest = 32;
    static constexpr int shapes = 4;

    int base = 0;
    std::vector<WavePoint> points;

    bool operator== (const Drawing&) const = default;
    bool isEmpty() const noexcept { return points.empty(); }

    bool isValid() const noexcept
    {
        const int count = int (points.size());
        if (base < 0 || base >= shapes || count < 2 || count > largest || points.front().x != 0.0f || points.back().x != 1.0f)
            return false;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto& p = points[i];
            if (! (p.y >= -1.0f && p.y <= 1.0f && p.bend >= -1.0f && p.bend <= 1.0f) || ! (p.x >= (i == 0 ? 0.0f : points[i - 1].x)) || ! (p.x <= 1.0f))
                return false;
        }
        return true;
    }

    static float bent (float t, float bend) noexcept
    {
        const float power = std::exp2 (3.0f * std::abs (bend));
        return bend >= 0.0f ? 1.0f - std::pow (1.0f - t, power) : std::pow (t, power);
    }

    /** Height at a place of the cycle, from 0 to 1. On a vertical line it is the side that follows. */
    float valueAt (float place) const noexcept
    {
        if (points.size() < 2)
            return 0.0f;
        size_t i = 0;
        while (i + 2 < points.size() && place >= points[i + 1].x)
            ++i;
        const auto& a = points[i];
        const auto& b = points[i + 1];
        const float width = b.x - a.x;
        return width < 1.0e-6f ? b.y : a.y + (b.y - a.y) * bent (std::clamp ((place - a.x) / width, 0.0f, 1.0f), a.bend);
    }

    /** The points that draw a fixed shape, to start from. */
    static Drawing of (int shape)
    {
        constexpr float q = 0.275f;
        switch (shape)
        {
            case 0: return { 0, { { 0.0f, 0.0f, q }, { 0.25f, 1.0f, -q }, { 0.5f, 0.0f, q }, { 0.75f, -1.0f, -q }, { 1.0f, 0.0f, 0.0f } } };
            case 1: return { 1, { { 0.0f, 0.0f, 0.0f }, { 0.25f, 1.0f, 0.0f }, { 0.75f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } } };
            case 2: return { 2, { { 0.0f, -1.0f, 0.0f }, { 0.96f, 1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f } } };
            case 3: return { 3, { { 0.0f, -1.0f, 0.0f }, { 0.03f, 1.0f, 0.0f }, { 0.5f, 1.0f, 0.0f }, { 0.53f, -1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f } } };
            default: return {};
        }
    }
};

/** A drawing as the audio thread reads it. It may change while it is read. */
class DrawnWave
{
public:
    /** Not for the audio thread. */
    void set (const Drawing& drawing) noexcept
    {
        if (! drawing.isValid())
        {
            base.store (-1, std::memory_order_relaxed);
            return;
        }
        for (size_t i = 0; i < table.size(); ++i)
            table[i].store (drawing.valueAt (float (i) / float (size)), std::memory_order_relaxed);
        base.store (drawing.base, std::memory_order_release);
    }

    bool replaces (int shape) const noexcept { return base.load (std::memory_order_acquire) == shape; }

    /** The mean height over the last part of the cycle, so vertical lines do not click. */
    float read (double cycles, double width) const noexcept
    {
        constexpr int reads = 8;
        const double back = std::clamp (width, 0.0, std::min (0.25, std::max (0.0, cycles)));
        double sum = 0.0;
        for (int i = 0; i < reads; ++i)
            sum += at (cycles - back * double (i) / double (reads));
        return float (sum / double (reads));
    }

private:
    static constexpr int size = 2048;

    double at (double cycles) const noexcept
    {
        const double place = (cycles - std::floor (cycles)) * double (size);
        const int i = std::clamp (int (place), 0, size - 1);
        const double part = place - double (i);
        return double (table[size_t (i)].load (std::memory_order_relaxed)) * (1.0 - part) + double (table[size_t (i + 1)].load (std::memory_order_relaxed)) * part;
    }

    std::array<std::atomic<float>, size_t (size + 1)> table {};
    std::atomic<int> base { -1 };
};
}
