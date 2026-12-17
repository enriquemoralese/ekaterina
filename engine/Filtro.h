#pragma once

#include <algorithm>
#include <cmath>

namespace ekaterina
{
class FiltroPasaBajos
{
public:
    void configurar (double corteHz, double fs, double q = 0.7071) noexcept
    {
        const double limite = std::min (corteHz, 0.45 * fs);
        g = float (std::tan (M_PI * limite / fs));
        k = float (1.0 / q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reiniciar() noexcept
    {
        ic1 = 0.0f;
        ic2 = 0.0f;
    }

    inline float procesar (float x) noexcept
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return v2;
    }

private:
    float g = 0.0f;
    float k = 1.4142f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float a3 = 0.0f;
    float ic1 = 0.0f;
    float ic2 = 0.0f;
};
}
