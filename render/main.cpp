#include "Motor.h"
#include "carga/Cargador.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <chrono>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
struct Opciones
{
    juce::File preset;
    juce::File midi;
    juce::File salida;
    juce::File muestras = ekaterina::carpetaMuestrasInstaladas();
    double fs = 48000.0;
    int bloque = 256;
    double colaMaxima = 40.0;
};

int fallar (const juce::String& mensaje)
{
    std::cerr << "error: " << mensaje << std::endl;
    return 1;
}

juce::File rutaArgumento (const juce::String& texto)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (texto);
}

bool leerOpciones (const juce::StringArray& args, Opciones& o, juce::String& error)
{
    for (int i = 1; i < args.size(); ++i)
    {
        const auto& clave = args[i];
        if (i + 1 >= args.size())
        {
            error = "falta el valor de " + clave;
            return false;
        }
        const auto valor = args[++i];
        if (clave == "--preset") o.preset = rutaArgumento (valor);
        else if (clave == "--midi") o.midi = rutaArgumento (valor);
        else if (clave == "--salida") o.salida = rutaArgumento (valor);
        else if (clave == "--muestras") o.muestras = rutaArgumento (valor);
        else if (clave == "--fs") o.fs = valor.getDoubleValue();
        else if (clave == "--bloque") o.bloque = valor.getIntValue();
        else
        {
            error = ekaterina::texto ("opción desconocida ") + clave;
            return false;
        }
    }
    if (o.preset == juce::File() || o.midi == juce::File() || o.salida == juce::File())
    {
        error = "uso: ekaterina-render --preset p.json --midi m.mid --salida s.wav [--muestras dir] [--fs 48000] [--bloque 256]";
        return false;
    }
    if (o.fs < 8000.0 || o.fs > 384000.0 || o.bloque < 1 || o.bloque > 8192)
    {
        error = "frecuencia o bloque fuera de rango";
        return false;
    }
    return true;
}

std::vector<ekaterina::EventoMidi> leerEventos (const juce::File& archivo, double fs, juce::String& error)
{
    std::vector<ekaterina::EventoMidi> eventos;
    juce::FileInputStream flujo (archivo);
    juce::MidiFile midi;
    if (! flujo.openedOk() || ! midi.readFrom (flujo))
    {
        error = "no se pudo leer el MIDI: " + archivo.getFullPathName();
        return eventos;
    }
    midi.convertTimestampTicksToSeconds();
    juce::MidiMessageSequence todo;
    for (int t = 0; t < midi.getNumTracks(); ++t)
        todo.addSequence (*midi.getTrack (t), 0.0);
    todo.sort();
    for (const auto* h : todo)
    {
        const auto& m = h->message;
        if (m.getRawDataSize() < 1 || m.getRawDataSize() > 3 || m.isSysEx() || m.isMetaEvent())
            continue;
        const auto* d = m.getRawData();
        ekaterina::EventoMidi e;
        e.muestra = int (std::llround (m.getTimeStamp() * fs));
        e.estado = d[0];
        e.dato1 = m.getRawDataSize() > 1 ? d[1] : 0;
        e.dato2 = m.getRawDataSize() > 2 ? d[2] : 0;
        eventos.push_back (e);
    }
    return eventos;
}
}

int main (int argc, char* argv[])
{
    juce::StringArray args (argv, argc);
    Opciones o;
    juce::String error;
    if (! leerOpciones (args, o, error))
        return fallar (error);

    const auto preset = juce::JSON::parse (o.preset.loadFileAsString());
    if (! preset.isObject())
        return fallar (ekaterina::texto ("preset inválido: ") + o.preset.getFullPathName());

    const auto mapa = o.muestras.getChildFile (preset["muestras"].toString());
    const auto inicioCarga = std::chrono::steady_clock::now();
    auto carga = ekaterina::cargarMapa (mapa);
    const double segundosCarga = std::chrono::duration<double> (std::chrono::steady_clock::now() - inicioCarga).count();
    if (carga.juego == nullptr)
        return fallar (carga.error);

    auto eventos = leerEventos (o.midi, o.fs, error);
    if (error.isNotEmpty())
        return fallar (error);

    ekaterina::Motor motor;
    if (const auto* parametros = preset["parametros"].getDynamicObject())
    {
        for (const auto& p : parametros->getProperties())
        {
            const auto id = p.name.toString().toStdString();
            auto* destino = ekaterina::parametroPorId (motor.parametros, id);
            if (destino == nullptr)
                return fallar (ekaterina::texto ("parámetro desconocido en el preset: ") + p.name.toString());
            const auto valor = float (double (p.value));
            for (const auto& d : ekaterina::descripcionesParametros)
                if (id == d.id && ! (valor >= d.rango.minimo && valor <= d.rango.maximo))
                    return fallar (ekaterina::texto ("parámetro fuera de rango en el preset: ") + p.name.toString());
            destino->store (valor);
        }
    }
    motor.preparar (o.fs);
    motor.publicarMuestras (carga.juego.get());

    const int ultimoEvento = eventos.empty() ? 0 : eventos.back().muestra;
    const int maximo = ultimoEvento + int (o.colaMaxima * o.fs);
    const int silencioNecesario = int (2.0 * o.fs);
    std::vector<float> izq;
    std::vector<float> der;
    std::vector<float> bloqueIzq (size_t (o.bloque));
    std::vector<float> bloqueDer (size_t (o.bloque));
    std::vector<ekaterina::EventoMidi> enBloque;
    enBloque.reserve (eventos.size());

    size_t siguiente = 0;
    int silencio = 0;
    double segundosProceso = 0.0;
    for (int inicio = 0; inicio < maximo; inicio += o.bloque)
    {
        enBloque.clear();
        while (siguiente < eventos.size() && eventos[siguiente].muestra < inicio + o.bloque)
        {
            auto e = eventos[siguiente++];
            e.muestra -= inicio;
            enBloque.push_back (e);
        }
        const auto t0 = std::chrono::steady_clock::now();
        motor.procesar (bloqueIzq.data(), bloqueDer.data(), o.bloque, enBloque.data(), int (enBloque.size()));
        segundosProceso += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        float picoBloque = 0.0f;
        for (int i = 0; i < o.bloque; ++i)
            picoBloque = std::max ({ picoBloque, std::abs (bloqueIzq[size_t (i)]), std::abs (bloqueDer[size_t (i)]) });
        izq.insert (izq.end(), bloqueIzq.begin(), bloqueIzq.end());
        der.insert (der.end(), bloqueDer.begin(), bloqueDer.end());
        silencio = picoBloque < 1.0e-5f ? silencio + o.bloque : 0;
        if (inicio > ultimoEvento && silencio >= silencioNecesario)
            break;
    }

    const auto total = int (izq.size()) - std::max (0, silencio - int (0.5 * o.fs));
    juce::AudioBuffer<float> buffer (2, total);
    buffer.copyFrom (0, 0, izq.data(), total);
    buffer.copyFrom (1, 0, der.data(), total);

    o.salida.getParentDirectory().createDirectory();
    o.salida.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> flujo = std::make_unique<juce::FileOutputStream> (o.salida);
    auto escritor = wav.createWriterFor (flujo, juce::AudioFormatWriterOptions {}
                                                    .withSampleRate (o.fs)
                                                    .withNumChannels (2)
                                                    .withBitsPerSample (24));
    if (escritor == nullptr || ! escritor->writeFromAudioSampleBuffer (buffer, 0, total))
        return fallar ("no se pudo escribir " + o.salida.getFullPathName());
    escritor.reset();

    const double segundosAudio = total / o.fs;
    std::cout << "{\"salida\": \"" << o.salida.getFullPathName() << "\", \"segundos\": " << segundosAudio
              << ", \"pico_dbfs\": " << juce::Decibels::gainToDecibels (buffer.getMagnitude (0, total), -200.0f)
              << ", \"carga_cpu_1_nucleo\": " << segundosProceso / std::max (segundosAudio, 1e-9)
              << ", \"ram_muestras_mb\": " << double (carga.juego->bytes()) / 1.0e6
              << ", \"segundos_carga\": " << segundosCarga << "}" << std::endl;
    return 0;
}
