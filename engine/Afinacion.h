#pragma once

#include <algorithm>

namespace ekaterina::afinacion
{
inline constexpr int notaInicioEstiramiento = 72;
inline constexpr int notaFinEstiramiento = 96;
inline constexpr double centsMaximos = 8.0;

constexpr double curvaCents (double nota)
{
    if (nota <= notaInicioEstiramiento)
        return 0.0;
    const double tramo = (nota - notaInicioEstiramiento) / double (notaFinEstiramiento - notaInicioEstiramiento);
    return centsMaximos * std::min (tramo, 1.0);
}
}
