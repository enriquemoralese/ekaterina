#pragma once

#include <algorithm>
#include <cmath>

namespace ekaterina
{
class Envolvente
{
public:
    enum class Etapa { inactiva, ataque, sosten, liberacion, corte };

    void preparar (double frecuencia) noexcept { fs = frecuencia; }

    void iniciar (double ataqueSegundos) noexcept
    {
        pasoAtaque = 1.0f / float (std::max (1.0, ataqueSegundos * fs));
        nivel = 0.0f;
        etapa = Etapa::ataque;
    }

    void liberar (double liberacionSegundos) noexcept
    {
        if (etapa == Etapa::inactiva || etapa == Etapa::corte)
            return;
        const double muestras = std::max (1.0, liberacionSegundos * fs);
        coeficiente = float (std::exp (std::log (umbralFinal) / muestras));
        etapa = Etapa::liberacion;
    }

    void cortar (double segundos) noexcept
    {
        if (etapa == Etapa::inactiva)
            return;
        pasoCorte = std::max (nivel, 1e-6f) / float (std::max (1.0, segundos * fs));
        etapa = Etapa::corte;
    }

    inline float siguiente() noexcept
    {
        switch (etapa)
        {
            case Etapa::ataque:
                nivel += pasoAtaque;
                if (nivel >= 1.0f)
                {
                    nivel = 1.0f;
                    etapa = Etapa::sosten;
                }
                break;
            case Etapa::sosten:
                break;
            case Etapa::liberacion:
                nivel *= coeficiente;
                if (nivel < umbralFinal)
                    terminar();
                break;
            case Etapa::corte:
                nivel -= pasoCorte;
                if (nivel <= 0.0f)
                    terminar();
                break;
            case Etapa::inactiva:
                break;
        }
        return nivel;
    }

    bool activa() const noexcept { return etapa != Etapa::inactiva; }
    bool liberando() const noexcept { return etapa == Etapa::liberacion || etapa == Etapa::corte; }
    float valor() const noexcept { return nivel; }

private:
    void terminar() noexcept
    {
        nivel = 0.0f;
        etapa = Etapa::inactiva;
    }

    static constexpr float umbralFinal = 1.0e-4f;
    double fs = 48000.0;
    float nivel = 0.0f;
    float pasoAtaque = 1.0f;
    float pasoCorte = 1.0f;
    float coeficiente = 0.999f;
    Etapa etapa = Etapa::inactiva;
};
}
