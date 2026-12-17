#include "Procesador.h"

#include "Editor.h"
#include "carga/Cargador.h"

namespace
{
constexpr int capacidadEventos = 4096;

juce::String textoValor (const ekaterina::DescripcionParametro& d, float valor)
{
    const juce::String id (d.id);
    if (id == "tonoHz")
        return valor >= d.rango.maximo - 1.0f ? juce::String ("Abierto")
                                               : valor >= 1000.0f ? juce::String (valor / 1000.0f, 1) + " kHz"
                                                                  : juce::String (juce::roundToInt (valor)) + " Hz";
    if (id == "volumenDb")
        return juce::String (valor, 1) + " dB";
    if (id == "ataqueMs")
        return valor < 10.0f ? juce::String (valor, 1) + " ms" : juce::String (juce::roundToInt (valor)) + " ms";
    if (id == "liberacionS")
        return juce::String (valor, 2) + " s";
    if (id == "dinamica")
        return juce::String (juce::roundToInt (valor * 100.0f)) + " %";
    return juce::String (juce::roundToInt (valor)) + " st";
}

juce::NormalisableRange<float> rangoDe (const ekaterina::DescripcionParametro& d)
{
    juce::NormalisableRange<float> rango (d.rango.minimo, d.rango.maximo, juce::String (d.id) == "rangoBend" ? 1.0f : 0.0f);
    if (d.logaritmico)
        rango.setSkewForCentre (std::sqrt (d.rango.minimo * d.rango.maximo));
    return rango;
}

juce::AudioProcessorValueTreeState::ParameterLayout crearParametros()
{
    juce::AudioProcessorValueTreeState::ParameterLayout capa;
    for (const auto& d : ekaterina::descripcionesParametros)
        capa.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { d.id, 1 },
            juce::String::fromUTF8 (d.nombre),
            rangoDe (d),
            d.rango.defecto,
            juce::AudioParameterFloatAttributes {}
                .withLabel (d.unidad)
                .withStringFromValueFunction ([d] (float valor, int) { return textoValor (d, valor); })));
    return capa;
}
}

class Procesador::HiloCarga final : public juce::Thread
{
public:
    explicit HiloCarga (Procesador& p) : juce::Thread ("Ekaterina carga"), duenio (p) {}

    void run() override
    {
        const auto mapa = ekaterina::carpetaMuestrasInstaladas().getChildFile ("piano").getChildFile ("mapa.json");
        auto resultado = ekaterina::cargarMapa (mapa, [this] { return threadShouldExit(); });
        if (threadShouldExit())
            return;
        juce::String mensaje = resultado.juego != nullptr
                                   ? "Listo: " + juce::String (resultado.juego->zonas.size()) + " muestras, "
                                         + juce::String (juce::roundToInt (double (resultado.juego->bytes()) / 1.0e6)) + " MB"
                                   : "Error: " + resultado.error;
        duenio.terminarCarga (std::move (resultado.juego), mensaje);
    }

private:
    Procesador& duenio;
};

Procesador::Procesador()
    : AudioProcessor (BusesProperties().withOutput ("Salida", juce::AudioChannelSet::stereo(), true)),
      parametros (*this, nullptr, "Ekaterina", crearParametros())
{
    for (size_t i = 0; i < ekaterina::descripcionesParametros.size(); ++i)
        valoresCrudos[i] = parametros.getRawParameterValue (ekaterina::descripcionesParametros[i].id);
    eventos.reserve (capacidadEventos);
    estadoTeclado.addListener (this);
    hiloCarga = std::make_unique<HiloCarga> (*this);
    hiloCarga->startThread();
}

Procesador::~Procesador()
{
    estadoTeclado.removeListener (this);
    hiloCarga->stopThread (5000);
}

void Procesador::terminarCarga (std::unique_ptr<ekaterina::JuegoMuestras> nuevo, const juce::String& mensaje)
{
    {
        const juce::ScopedLock candado (candadoMensaje);
        mensajeCarga = mensaje;
    }
    if (nuevo == nullptr)
        return;
    juego = std::move (nuevo);
    motor.publicarMuestras (juego.get());
}

juce::String Procesador::estadoCarga() const
{
    const juce::ScopedLock candado (candadoMensaje);
    return mensajeCarga;
}

void Procesador::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    derechoTemporal.assign (size_t (std::max (samplesPerBlock, 512)), 0.0f);
    motor.preparar (sampleRate);
}

bool Procesador::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto salida = layouts.getMainOutputChannelSet();
    return salida == juce::AudioChannelSet::stereo() || salida == juce::AudioChannelSet::mono();
}

void Procesador::empujarEventoTeclado (uint8_t estado, uint8_t dato1, uint8_t dato2) noexcept
{
    const auto escritura = filaTeclado.write (1);
    if (escritura.blockSize1 > 0)
        eventosTeclado[size_t (escritura.startIndex1)] = { 0, estado, dato1, dato2 };
}

void Procesador::handleNoteOn (juce::MidiKeyboardState*, int, int nota, float velocidad)
{
    empujarEventoTeclado (0x90, uint8_t (nota), uint8_t (juce::jlimit (1, 127, juce::roundToInt (velocidad * 127.0f))));
}

void Procesador::handleNoteOff (juce::MidiKeyboardState*, int, int nota, float)
{
    empujarEventoTeclado (0x80, uint8_t (nota), 0);
}

void Procesador::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals sinDenormales;

    for (size_t i = 0; i < ekaterina::descripcionesParametros.size(); ++i)
        ekaterina::parametroPorId (motor.parametros, ekaterina::descripcionesParametros[i].id)
            ->store (valoresCrudos[i]->load (std::memory_order_relaxed), std::memory_order_relaxed);

    eventos.clear();
    const auto lectura = filaTeclado.read (filaTeclado.getNumReady());
    for (int i = 0; i < lectura.blockSize1 && eventos.size() < capacidadEventos; ++i)
        eventos.push_back (eventosTeclado[size_t (lectura.startIndex1 + i)]);
    for (int i = 0; i < lectura.blockSize2 && eventos.size() < capacidadEventos; ++i)
        eventos.push_back (eventosTeclado[size_t (lectura.startIndex2 + i)]);

    for (const auto metadatos : midi)
    {
        if (eventos.size() >= capacidadEventos)
            break;
        if (metadatos.numBytes < 1 || metadatos.numBytes > 3)
            continue;
        ekaterina::EventoMidi e;
        e.muestra = juce::jlimit (0, buffer.getNumSamples() - 1, metadatos.samplePosition);
        e.estado = metadatos.data[0];
        e.dato1 = metadatos.numBytes > 1 ? metadatos.data[1] : 0;
        e.dato2 = metadatos.numBytes > 2 ? metadatos.data[2] : 0;
        eventos.push_back (e);
    }
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() >= 2)
    {
        motor.procesar (buffer.getWritePointer (0), buffer.getWritePointer (1), n, eventos.data(), int (eventos.size()));
        for (int c = 2; c < buffer.getNumChannels(); ++c)
            buffer.clear (c, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        auto* mono = buffer.getWritePointer (0);
        int hecho = 0;
        size_t primerEvento = 0;
        while (hecho < n)
        {
            const int trozo = std::min (n - hecho, int (derechoTemporal.size()));
            size_t ultimoEvento = primerEvento;
            while (ultimoEvento < eventos.size() && eventos[ultimoEvento].muestra < hecho + trozo)
                eventos[ultimoEvento++].muestra -= hecho;
            motor.procesar (mono + hecho, derechoTemporal.data(), trozo, eventos.data() + primerEvento, int (ultimoEvento - primerEvento));
            for (int i = 0; i < trozo; ++i)
                mono[hecho + i] = 0.5f * (mono[hecho + i] + derechoTemporal[size_t (i)]);
            primerEvento = ultimoEvento;
            hecho += trozo;
        }
    }
    midi.clear();
}

juce::AudioProcessorEditor* Procesador::createEditor()
{
    return new Editor (*this);
}

void Procesador::getStateInformation (juce::MemoryBlock& destData)
{
    auto estadoActual = parametros.copyState();
    estadoActual.setProperty ("esquema", esquemaEstado, nullptr);
    estadoActual.setProperty ("preset", nombrePreset, nullptr);
    if (auto xml = estadoActual.createXml())
        copyXmlToBinary (*xml, destData);
}

void Procesador::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (parametros.state.getType()))
        return;
    parametros.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Procesador();
}
