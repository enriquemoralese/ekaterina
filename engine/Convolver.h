#pragma once

#include <Accelerate/Accelerate.h>

#include <array>
#include <memory>
#include <vector>

namespace ekaterina
{
class Fourier
{
public:
    explicit Fourier (int sizeLog2) : log2n (vDSP_Length (sizeLog2)), size (1 << sizeLog2), setup (vDSP_create_fftsetup (log2n, kFFTRadix2)) {}
    ~Fourier() { vDSP_destroy_fftsetup (setup); }
    Fourier (const Fourier&) = delete;
    Fourier& operator= (const Fourier&) = delete;

    int half() const noexcept { return size / 2; }
    void forward (const float* time, float* spectrum) const noexcept;
    void inverse (float* spectrum, float* time) const noexcept;

    /** Adds the product of two packed spectra to a third. */
    static void multiplyAdd (const float* a, const float* b, float* sum, int half) noexcept;

private:
    vDSP_Length log2n;
    int size;
    FFTSetup setup;
};

/** A stereo impulse response cut into short partitions for the start and long ones for the tail. */
struct SpaceKernel
{
    static constexpr int shortBlock = 256;
    static constexpr int longBlock = 4096;
    static constexpr int shortParts = 2 * longBlock / shortBlock;
    /** Twelve seconds at 96 kHz. */
    static constexpr int maxLongParts = 280;
    /** Where the types and the dropped recordings end since the first version, so finished songs keep their tails. */
    static constexpr int firstLongest = 162 * longBlock;
    static constexpr int longest = (2 + maxLongParts) * longBlock;

    SpaceKernel (const float* left, const float* right, int length);

    int longParts = 0;
    int length = 0;
    std::array<std::vector<float>, 2> head;
    std::array<std::vector<float>, 2> tail;
};

class Convolver
{
public:
    static constexpr int latency = SpaceKernel::shortBlock;

    /** Takes the memory of the longest space. Called when the first space arrives, never from the audio thread. */
    void allocate();
    bool isAllocated() const noexcept { return shortFft != nullptr; }
    void reset() noexcept;
    bool isIdle() const noexcept { return idle; }

    /** Adds the wet signal to both channels, gliding to the new mix. The kernel may change between calls. */
    void process (float* left, float* right, int numSamples, const SpaceKernel& kernel, float mix) noexcept;

private:
    static constexpr int steps = SpaceKernel::longBlock / SpaceKernel::shortBlock;

    struct Channel
    {
        std::vector<float> input, history, shortSpectra, longSpectra, sum, longSum, scratch, longScratch, output, longOutput, pendingLong;
    };

    void turn (const SpaceKernel& kernel) noexcept;

    std::unique_ptr<Fourier> shortFft, longFft;
    std::array<Channel, 2> channels;
    int fill = 0;
    int step = 0;
    int shortSlot = 0;
    int longSlot = 0;
    int quiet = 0;
    float gain = 0.0f;
    bool idle = true;
};
}
