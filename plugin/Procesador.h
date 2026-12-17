#pragma once

#include "Motor.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>
#include <vector>

class Procesador final : public juce::AudioProcessor,
                         private juce::MidiKeyboardState::Listener
{
public:
    static constexpr int esquemaEstado = 1;

    Procesador();
    ~Procesador() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return nombrePreset; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& estado() noexcept { return parametros; }
    juce::MidiKeyboardState& teclado() noexcept { return estadoTeclado; }
    juce::String estadoCarga() const;

    static inline const juce::String nombrePreset { "Piano Fase 1" };

private:
    class HiloCarga;

    void handleNoteOn (juce::MidiKeyboardState*, int canal, int nota, float velocidad) override;
    void handleNoteOff (juce::MidiKeyboardState*, int canal, int nota, float velocidad) override;
    void empujarEventoTeclado (uint8_t estado, uint8_t dato1, uint8_t dato2) noexcept;
    void terminarCarga (std::unique_ptr<ekaterina::JuegoMuestras> juego, const juce::String& mensaje);

    juce::AudioProcessorValueTreeState parametros;
    std::array<std::atomic<float>*, ekaterina::descripcionesParametros.size()> valoresCrudos {};
    ekaterina::Motor motor;
    juce::MidiKeyboardState estadoTeclado;

    static constexpr int capacidadTeclado = 256;
    juce::AbstractFifo filaTeclado { capacidadTeclado };
    std::array<ekaterina::EventoMidi, capacidadTeclado> eventosTeclado {};

    std::vector<ekaterina::EventoMidi> eventos;
    std::vector<float> derechoTemporal = std::vector<float> (512, 0.0f);
    std::unique_ptr<ekaterina::JuegoMuestras> juego;
    std::unique_ptr<HiloCarga> hiloCarga;
    mutable juce::CriticalSection candadoMensaje;
    juce::String mensajeCarga { "Cargando muestras..." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Procesador)
};
