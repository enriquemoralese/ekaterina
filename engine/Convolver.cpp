#include "Convolver.h"

#include <algorithm>
#include <cmath>

namespace ekaterina
{
void Fourier::forward (const float* time, float* spectrum) const noexcept
{
    DSPSplitComplex split { spectrum, spectrum + size / 2 };
    vDSP_ctoz (reinterpret_cast<const DSPComplex*> (time), 2, &split, 1, vDSP_Length (size / 2));
    vDSP_fft_zrip (setup, &split, 1, log2n, kFFTDirection_Forward);
}

void Fourier::inverse (float* spectrum, float* time) const noexcept
{
    DSPSplitComplex split { spectrum, spectrum + size / 2 };
    vDSP_fft_zrip (setup, &split, 1, log2n, kFFTDirection_Inverse);
    vDSP_ztoc (&split, 1, reinterpret_cast<DSPComplex*> (time), 2, vDSP_Length (size / 2));
    const float scale = 1.0f / (4.0f * float (size));
    vDSP_vsmul (time, 1, &scale, time, 1, vDSP_Length (size));
}

void Fourier::multiplyAdd (const float* a, const float* b, float* sum, int half) noexcept
{
    const float zero = sum[0] + a[0] * b[0];
    const float top = sum[half] + a[half] * b[half];
    DSPSplitComplex x { const_cast<float*> (a), const_cast<float*> (a) + half };
    DSPSplitComplex y { const_cast<float*> (b), const_cast<float*> (b) + half };
    DSPSplitComplex z { sum, sum + half };
    vDSP_zvma (&x, 1, &y, 1, &z, 1, &z, 1, vDSP_Length (half));
    sum[0] = zero;
    sum[half] = top;
}

SpaceKernel::SpaceKernel (const float* left, const float* right, int samples)
{
    length = std::min (samples, longBlock * (2 + maxLongParts));
    longParts = std::max (0, (length - 2 * longBlock + longBlock - 1) / longBlock);
    const Fourier small (9);
    const Fourier large (13);
    for (int c = 0; c < 2; ++c)
    {
        const float* source = c == 0 ? left : right;
        const auto cut = [&] (const Fourier& fft, int start, int block, float* target)
        {
            std::vector<float> time (size_t (2 * block), 0.0f);
            for (int i = 0; i < block && start + i < length; ++i)
                time[size_t (i)] = source[start + i];
            fft.forward (time.data(), target);
        };
        head[size_t (c)].assign (size_t (shortParts * 2 * shortBlock), 0.0f);
        for (int p = 0; p < shortParts; ++p)
            cut (small, p * shortBlock, shortBlock, head[size_t (c)].data() + p * 2 * shortBlock);
        tail[size_t (c)].assign (size_t (longParts * 2 * longBlock), 0.0f);
        for (int p = 0; p < longParts; ++p)
            cut (large, (2 + p) * longBlock, longBlock, tail[size_t (c)].data() + p * 2 * longBlock);
    }
}

void Convolver::prepare()
{
    constexpr auto small = size_t (SpaceKernel::shortBlock);
    constexpr auto large = size_t (SpaceKernel::longBlock);
    if (shortFft == nullptr)
    {
        shortFft = std::make_unique<Fourier> (9);
        longFft = std::make_unique<Fourier> (13);
    }
    for (auto& c : channels)
    {
        c.input.assign (2 * small, 0.0f);
        c.history.assign (2 * large, 0.0f);
        c.shortSpectra.assign (2 * small * size_t (SpaceKernel::shortParts), 0.0f);
        c.longSpectra.assign (2 * large * size_t (SpaceKernel::maxLongParts), 0.0f);
        c.sum.assign (2 * small, 0.0f);
        c.scratch.assign (2 * small, 0.0f);
        c.longSum.assign (2 * large, 0.0f);
        c.longScratch.assign (2 * large, 0.0f);
        c.output.assign (small, 0.0f);
        c.longOutput.assign (large, 0.0f);
        c.pendingLong.assign (large, 0.0f);
    }
    idle = false;
    reset();
}

void Convolver::reset() noexcept
{
    if (idle)
        return;
    for (auto& c : channels)
        for (auto* v : { &c.input, &c.history, &c.shortSpectra, &c.longSpectra, &c.sum, &c.longSum, &c.output, &c.longOutput, &c.pendingLong })
            std::fill (v->begin(), v->end(), 0.0f);
    fill = step = shortSlot = longSlot = quiet = 0;
    gain = 0.0f;
    idle = true;
}

void Convolver::turn (const SpaceKernel& kernel) noexcept
{
    constexpr int small = SpaceKernel::shortBlock;
    constexpr int large = SpaceKernel::longBlock;
    for (size_t ch = 0; ch < 2; ++ch)
    {
        auto& c = channels[ch];
        std::copy (c.input.begin() + small, c.input.end(), c.history.begin() + large + step * small);

        shortFft->forward (c.input.data(), c.shortSpectra.data() + shortSlot * 2 * small);
        std::fill (c.sum.begin(), c.sum.end(), 0.0f);
        for (int p = 0; p < SpaceKernel::shortParts; ++p)
        {
            const int slot = (shortSlot - p + SpaceKernel::shortParts) % SpaceKernel::shortParts;
            Fourier::multiplyAdd (c.shortSpectra.data() + slot * 2 * small, kernel.head[ch].data() + p * 2 * small, c.sum.data(), small);
        }
        shortFft->inverse (c.sum.data(), c.scratch.data());
        for (int i = 0; i < small; ++i)
            c.output[size_t (i)] = c.scratch[size_t (small + i)] + c.longOutput[size_t (step * small + i)];
        std::copy (c.input.begin() + small, c.input.end(), c.input.begin());

        const int parts = kernel.longParts;
        const int to = std::min (parts, parts * (step + 1) / (steps - 1));
        for (int p = parts * step / (steps - 1); p < to; ++p)
        {
            const int slot = (longSlot - p + SpaceKernel::maxLongParts) % SpaceKernel::maxLongParts;
            Fourier::multiplyAdd (c.longSpectra.data() + slot * 2 * large, kernel.tail[ch].data() + p * 2 * large, c.longSum.data(), large);
        }
        if (step == steps - 1)
        {
            longFft->inverse (c.longSum.data(), c.longScratch.data());
            std::copy (c.longScratch.begin() + large, c.longScratch.end(), c.pendingLong.begin());
            std::fill (c.longSum.begin(), c.longSum.end(), 0.0f);
            std::swap (c.longOutput, c.pendingLong);
        }
    }
    shortSlot = (shortSlot + 1) % SpaceKernel::shortParts;
    if (++step == steps)
    {
        step = 0;
        longSlot = (longSlot + 1) % SpaceKernel::maxLongParts;
        for (auto& c : channels)
        {
            longFft->forward (c.history.data(), c.longSpectra.data() + longSlot * 2 * large);
            std::copy (c.history.begin() + large, c.history.end(), c.history.begin());
        }
    }
}

void Convolver::process (float* left, float* right, int numSamples, const SpaceKernel& kernel, float mix) noexcept
{
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        peak = std::max ({ peak, std::abs (left[i]), std::abs (right[i]) });
    const bool silent = peak < 1.0e-6f;
    if (idle && (silent || mix <= 0.0f))
    {
        gain = 0.0f;
        return;
    }
    idle = false;
    quiet = silent ? quiet + numSamples : 0;
    const float stepSize = (mix - gain) / float (std::max (1, numSamples));
    for (int i = 0; i < numSamples; ++i)
    {
        const auto at = size_t (fill);
        channels[0].input[size_t (SpaceKernel::shortBlock) + at] = left[i];
        channels[1].input[size_t (SpaceKernel::shortBlock) + at] = right[i];
        gain += stepSize;
        left[i] += gain * channels[0].output[at];
        right[i] += gain * channels[1].output[at];
        if (++fill == SpaceKernel::shortBlock)
        {
            fill = 0;
            turn (kernel);
        }
    }
    gain = mix;
    if (quiet > kernel.length + 3 * SpaceKernel::longBlock)
        reset();
}
}
