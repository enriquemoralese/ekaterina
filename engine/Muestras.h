#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ekaterina
{
inline constexpr int margenInterpolacion = 16;

struct Zona
{
    int notaRaiz = 60;
    int notaMin = 0;
    int notaMax = 127;
    int velMin = 1;
    int velMax = 127;
    double centsCorreccion = 0.0;
    float ganancia = 1.0f;
    double frecuencia = 48000.0;
    std::vector<float> izquierdo;
    std::vector<float> derecho;

    int64_t largo() const noexcept
    {
        return static_cast<int64_t> (izquierdo.size()) - 2 * margenInterpolacion;
    }

    double velCentro() const noexcept { return 0.5 * (velMin + velMax); }
};

Zona crearZona (const float* izquierdo, const float* derecho, int64_t largo, double frecuencia);

struct JuegoMuestras
{
    std::string nombre;
    std::vector<Zona> zonas;

    std::size_t bytes() const noexcept
    {
        std::size_t total = 0;
        for (const auto& z : zonas)
            total += (z.izquierdo.size() + z.derecho.size()) * sizeof (float);
        return total;
    }
};
}
