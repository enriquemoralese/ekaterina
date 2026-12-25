#pragma once

#include <array>
#include <atomic>
#include <cstdint>

/** The latest sound that left the plugin, for drawing its spectrum. It writes nothing while nobody looks. */
class Scope
{
public:
    static constexpr int size = 16384;

    void watch (bool on) noexcept
    {
        if (on && ! isWatched())
            begin.store (written(), std::memory_order_relaxed);
        watched.store (on, std::memory_order_relaxed);
    }
    bool isWatched() const noexcept { return watched.load (std::memory_order_relaxed); }

    void write (const float* left, const float* right, int n) noexcept
    {
        if (! isWatched())
            return;
        const auto start = end.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const auto at = size_t (start + uint32_t (i)) % size_t (size);
            channels[0][at].store (left[i], std::memory_order_relaxed);
            channels[1][at].store (right[i], std::memory_order_relaxed);
        }
        end.store (start + uint32_t (n), std::memory_order_release);
    }

    /** True when the last n samples are in one piece, without the gap left while nobody looked. */
    bool holds (int n) const noexcept { return written() - begin.load (std::memory_order_relaxed) >= uint32_t (n); }

    /** How many samples have been written, to know whether there is anything new. */
    uint32_t written() const noexcept { return end.load (std::memory_order_acquire); }

    void read (int channel, float* target, int n) const noexcept
    {
        const auto start = written() - uint32_t (n);
        for (int i = 0; i < n; ++i)
            target[i] = channels[size_t (channel)][size_t (start + uint32_t (i)) % size_t (size)].load (std::memory_order_relaxed);
    }

private:
    std::array<std::array<std::atomic<float>, size_t (size)>, 2> channels {};
    std::atomic<uint32_t> end { 0 };
    std::atomic<uint32_t> begin { 0 };
    std::atomic<bool> watched { false };
};
