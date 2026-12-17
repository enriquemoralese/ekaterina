#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace ekaterina
{
template <int Capacity>
class PartialBank
{
public:
    static constexpr int capacity = Capacity;

    void clear() noexcept { count = 0; }

    bool add (double ratio, float amplitude, double t60Seconds, float panLeft, float panRight, double fundamentalHz, double sampleRate) noexcept
    {
        if (count >= Capacity || amplitude <= 0.0f || ratio * fundamentalHz >= 0.45 * sampleRate)
            return false;
        const int i = count++;
        ratios[size_t (i)] = ratio;
        re[size_t (i)] = 1.0f;
        im[size_t (i)] = 0.0f;
        amp[size_t (i)] = amplitude;
        decay[size_t (i)] = float (std::exp (std::log (1.0e-3) / (std::max (t60Seconds, 1.0e-3) * sampleRate)));
        left[size_t (i)] = panLeft;
        right[size_t (i)] = panRight;
        setRotation (i, fundamentalHz, sampleRate);
        return true;
    }

    void retune (double fundamentalHz, double sampleRate) noexcept
    {
        for (int i = 0; i < count; ++i)
            setRotation (i, fundamentalHz, sampleRate);
    }

    inline void render (float& outLeft, float& outRight) noexcept
    {
        float l = 0.0f;
        float r = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            const float v = im[size_t (i)] * amp[size_t (i)];
            const float nr = re[size_t (i)] * cosStep[size_t (i)] - im[size_t (i)] * sinStep[size_t (i)];
            const float ni = re[size_t (i)] * sinStep[size_t (i)] + im[size_t (i)] * cosStep[size_t (i)];
            re[size_t (i)] = nr;
            im[size_t (i)] = ni;
            amp[size_t (i)] *= decay[size_t (i)];
            l += v * left[size_t (i)];
            r += v * right[size_t (i)];
        }
        outLeft += l;
        outRight += r;
    }

    void maintain (float silenceThreshold) noexcept
    {
        int w = 0;
        for (int i = 0; i < count; ++i)
        {
            if (amp[size_t (i)] < silenceThreshold)
                continue;
            const float n = 1.5f - 0.5f * (re[size_t (i)] * re[size_t (i)] + im[size_t (i)] * im[size_t (i)]);
            if (w != i)
            {
                ratios[size_t (w)] = ratios[size_t (i)];
                cosStep[size_t (w)] = cosStep[size_t (i)];
                sinStep[size_t (w)] = sinStep[size_t (i)];
                amp[size_t (w)] = amp[size_t (i)];
                decay[size_t (w)] = decay[size_t (i)];
                left[size_t (w)] = left[size_t (i)];
                right[size_t (w)] = right[size_t (i)];
            }
            re[size_t (w)] = re[size_t (i)] * n;
            im[size_t (w)] = im[size_t (i)] * n;
            ++w;
        }
        count = w;
    }

    int size() const noexcept { return count; }

private:
    void setRotation (int i, double fundamentalHz, double sampleRate) noexcept
    {
        const double w = 2.0 * M_PI * ratios[size_t (i)] * fundamentalHz / sampleRate;
        cosStep[size_t (i)] = float (std::cos (w));
        sinStep[size_t (i)] = float (std::sin (w));
        if (ratios[size_t (i)] * fundamentalHz >= 0.45 * sampleRate)
            amp[size_t (i)] = 0.0f;
    }

    int count = 0;
    std::array<double, Capacity> ratios {};
    alignas (16) std::array<float, Capacity> re {};
    alignas (16) std::array<float, Capacity> im {};
    alignas (16) std::array<float, Capacity> cosStep {};
    alignas (16) std::array<float, Capacity> sinStep {};
    alignas (16) std::array<float, Capacity> amp {};
    alignas (16) std::array<float, Capacity> decay {};
    alignas (16) std::array<float, Capacity> left {};
    alignas (16) std::array<float, Capacity> right {};
};
}
