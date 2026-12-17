#include "Cargador.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <cmath>
#include <atomic>
#include <chrono>
#include <limits>
#include <thread>
#include <vector>

namespace ekaterina
{
namespace
{
bool datosIntegros (const juce::MemoryBlock& datos, const juce::var& zona)
{
    if (! zona.hasProperty ("bytes") || ! zona.hasProperty ("sha256"))
        return false;
    if (static_cast<juce::int64> (datos.getSize()) != static_cast<juce::int64> (zona["bytes"]))
        return false;
    return juce::SHA256 (datos).toHexString() == zona["sha256"].toString();
}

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

static juce::String cargarZona (const juce::File& mapa, const juce::var& z, Zona& destino)
{
    const auto archivo = mapa.getSiblingFile (z["archivo"].toString());
    juce::MemoryBlock datos;
    if (! archivo.loadFileAsData (datos) || ! datosIntegros (datos, z))
        return texto ("archivo incompleto, dañado o sin huella en el mapa: ") + archivo.getFullPathName();

    juce::AudioFormatManager formatos;
    formatos.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> lector (
        formatos.createReaderFor (std::make_unique<juce::MemoryInputStream> (datos, false)));
    if (lector == nullptr)
        return "no se pudo leer: " + archivo.getFullPathName();
    if (lector->lengthInSamples < 1 || lector->lengthInSamples > std::numeric_limits<int>::max() || lector->sampleRate < 8000.0
        || lector->numChannels < 1 || lector->numChannels > 2)
        return "formato no admitido: " + archivo.getFullPathName();

    const auto largo = static_cast<int> (lector->lengthInSamples);
    juce::AudioBuffer<float> buffer (2, largo);
    buffer.clear();
    if (! lector->read (&buffer, 0, largo, 0, true, true))
        return "no se pudo decodificar: " + archivo.getFullPathName();
    if (lector->numChannels == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, largo);

    destino = crearZona (buffer.getReadPointer (0), buffer.getReadPointer (1), largo, lector->sampleRate);
    destino.notaRaiz = z["raiz"];
    destino.notaMin = z["notaMin"];
    destino.notaMax = z["notaMax"];
    destino.velMin = z["velMin"];
    destino.velMax = z["velMax"];
    destino.centsCorreccion = z.getProperty ("cents", 0.0);
    destino.ganancia = std::pow (10.0f, float (double (z.getProperty ("gananciaDb", 0.0))) / 20.0f);
    return {};
}

ResultadoCarga cargarMapa (const juce::File& mapa, const std::function<bool()>& debeCancelar)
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
    for (const auto& z : *zonas)
    {
        if (auto problema = validarZona (z); problema.isNotEmpty())
        {
            resultado.error = problema;
            return resultado;
        }
    }

    auto juego = std::make_unique<JuegoMuestras>();
    juego->nombre = raiz["nombre"].toString().toStdString();
    juego->zonas.resize (static_cast<std::size_t> (zonas->size()));
    std::vector<juce::String> errores (juego->zonas.size());
    std::atomic<int> siguiente { 0 };
    std::atomic<bool> cancelado { false };

    auto trabajar = [&]
    {
        for (int i = siguiente++; i < zonas->size() && ! cancelado.load(); i = siguiente++)
        {
            errores[size_t (i)] = cargarZona (mapa, zonas->getReference (i), juego->zonas[size_t (i)]);
            if (errores[size_t (i)].isNotEmpty())
                cancelado = true;
        }
    };

    const int hilos = juce::jlimit (1, 8, int (std::thread::hardware_concurrency()) - 1);
    std::vector<std::thread> trabajadores;
    for (int h = 0; h < hilos; ++h)
        trabajadores.emplace_back (trabajar);
    while (siguiente.load() < zonas->size() && ! cancelado.load())
    {
        if (debeCancelar && debeCancelar())
            cancelado = true;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    for (auto& t : trabajadores)
        t.join();

    for (const auto& e : errores)
    {
        if (e.isNotEmpty())
        {
            resultado.error = e;
            return resultado;
        }
    }
    if (cancelado.load())
    {
        resultado.error = "carga cancelada";
        return resultado;
    }

    resultado.juego = std::move (juego);
    return resultado;
}
}
