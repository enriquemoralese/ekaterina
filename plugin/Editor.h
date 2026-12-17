#pragma once

#include "Procesador.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

class Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Procesador&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Perilla
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label etiqueta;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> enlace;
    };

    void timerCallback() override;

    Procesador& procesador;
    juce::LookAndFeel_V4 estilo;
    std::array<Perilla, ekaterina::descripcionesParametros.size()> perillas;
    juce::Label estado;
    juce::MidiKeyboardComponent teclado;
};
