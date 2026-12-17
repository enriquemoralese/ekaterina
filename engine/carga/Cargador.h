#pragma once

#include "../Muestras.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

namespace ekaterina
{
inline juce::String texto (const char* utf8)
{
    return juce::String::fromUTF8 (utf8);
}

struct ResultadoCarga
{
    std::unique_ptr<JuegoMuestras> juego;
    juce::String error;
};

ResultadoCarga cargarMapa (const juce::File& mapa, const std::function<bool()>& debeCancelar = {});
juce::File carpetaMuestrasInstaladas();
}
