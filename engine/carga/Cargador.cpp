#include "Cargador.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

namespace ekaterina
{
namespace
{
juce::String validarZona (const juce::var& z)
{
    for (const auto* campo : { "archivo", "raiz", "notaMin", "notaMax", "velMin", "velMax" })
        if (! z.hasProperty (campo))
            return "zona sin campo " + juce::String (campo);
    const int raiz = z["raiz"];
    const int notaMin = z["notaMin"];
    const int notaMax = z["notaMax"];
    const int velMin = z["velMin"];
    const int velMax = z["velMax"];
    if (raiz < 0 || raiz > 127 || notaMin < 0 || notaMax > 127 || notaMin > notaMax)
        return "zona con notas fuera de rango: " + z["archivo"].toString();
    if (velMin < 1 || velMax > 127 || velMin > velMax)
        return "zona con velocidades fuera de rango: " + z["archivo"].toString();
    return {};
}
}

juce::File carpetaMuestrasInstaladas()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support")
        .getChildFile ("Ekaterina")
        .getChildFile ("Muestras");
}

ResultadoCarga cargarMapa (const juce::File& mapa)
{
    ResultadoCarga resultado;
    if (! mapa.existsAsFile())
    {
        resultado.error = "no existe el mapa de muestras: " + mapa.getFullPathName();
        return resultado;
    }

    const auto raiz = juce::JSON::parse (mapa.loadFileAsString());
    const auto* zonas = raiz["zonas"].getArray();
    if (zonas == nullptr || zonas->isEmpty())
    {
        resultado.error = "el mapa no tiene zonas: " + mapa.getFullPathName();
        return resultado;
    }

    juce::AudioFormatManager formatos;
    formatos.registerBasicFormats();

    auto juego = std::make_unique<JuegoMuestras>();
    juego->nombre = raiz["nombre"].toString().toStdString();
    juego->zonas.reserve (static_cast<std::size_t> (zonas->size()));

    for (const auto& z : *zonas)
    {
        if (auto problema = validarZona (z); problema.isNotEmpty())
        {
            resultado.error = problema;
            return resultado;
        }
        const auto archivo = mapa.getSiblingFile (z["archivo"].toString());
        std::unique_ptr<juce::AudioFormatReader> lector (formatos.createReaderFor (archivo));
        if (lector == nullptr)
        {
            resultado.error = "no se pudo leer: " + archivo.getFullPathName();
            return resultado;
        }
        const auto largo = static_cast<int> (lector->lengthInSamples);
        juce::AudioBuffer<float> buffer (2, largo);
        lector->read (&buffer, 0, largo, 0, true, true);
        if (lector->numChannels == 1)
            buffer.copyFrom (1, 0, buffer, 0, 0, largo);

        auto zona = crearZona (buffer.getReadPointer (0), buffer.getReadPointer (1), largo, lector->sampleRate);
        zona.notaRaiz = z["raiz"];
        zona.notaMin = z["notaMin"];
        zona.notaMax = z["notaMax"];
        zona.velMin = z["velMin"];
        zona.velMax = z["velMax"];
        zona.centsCorreccion = z.getProperty ("cents", 0.0);
        zona.ganancia = std::pow (10.0f, float (double (z.getProperty ("gananciaDb", 0.0))) / 20.0f);
        juego->zonas.push_back (std::move (zona));
    }

    resultado.juego = std::move (juego);
    return resultado;
}
}
