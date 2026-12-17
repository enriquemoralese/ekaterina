#pragma once

#include "../Muestras.h"

#include <juce_core/juce_core.h>

#include <memory>

namespace ekaterina
{
struct ResultadoCarga
{
    std::unique_ptr<JuegoMuestras> juego;
    juce::String error;
};

ResultadoCarga cargarMapa (const juce::File& mapa);
juce::File carpetaMuestrasInstaladas();
}
