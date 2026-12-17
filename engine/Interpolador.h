#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ekaterina
{
class InterpoladorSinc
{
public:
    static constexpr int puntos = 16;
    static constexpr int fases = 512;
    static constexpr double corte = 0.9;
    static constexpr double betaKaiser = 9.0;

    InterpoladorSinc() noexcept
    {
        const int mitad = puntos / 2;
        for (int f = 0; f <= fases; ++f)
        {
            const double fraccion = double (f) / fases;
            double suma = 0.0;
            std::array<double, puntos> fila {};
            for (int k = 0; k < puntos; ++k)
            {
                const double x = double (k - mitad + 1) - fraccion;
                const double sinc = std::abs (x) < 1e-12 ? 1.0 : std::sin (M_PI * corte * x) / (M_PI * corte * x);
                const double r = x / mitad;
                const double ventana = std::abs (r) >= 1.0 ? 0.0 : besselI0 (betaKaiser * std::sqrt (1.0 - r * r)) / besselI0 (betaKaiser);
                fila[size_t (k)] = sinc * ventana;
                suma += fila[size_t (k)];
            }
            for (int k = 0; k < puntos; ++k)
                tabla[size_t (f * puntos + k)] = float (fila[size_t (k)] / suma);
        }
    }

    inline float leer (const float* datos, int64_t indice, float fraccion) const noexcept
    {
        const float posicionFase = std::clamp (fraccion, 0.0f, 1.0f) * fases;
        const int fase = std::min (static_cast<int> (posicionFase), fases - 1);
        const float mezcla = posicionFase - float (fase);
        const float* a = tabla.data() + fase * puntos;
        const float* b = a + puntos;
        const float* origen = datos + indice - (puntos / 2 - 1);
        float acumA = 0.0f;
        float acumB = 0.0f;
        for (int k = 0; k < puntos; ++k)
        {
            acumA += a[k] * origen[k];
            acumB += b[k] * origen[k];
        }
        return acumA + mezcla * (acumB - acumA);
    }

private:
    static double besselI0 (double x) noexcept
    {
        double suma = 1.0;
        double termino = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            termino *= (x / (2.0 * k)) * (x / (2.0 * k));
            suma += termino;
            if (termino < 1e-12 * suma)
                break;
        }
        return suma;
    }

    std::array<float, (fases + 1) * puntos> tabla {};
};
}
