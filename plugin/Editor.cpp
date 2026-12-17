#include "Editor.h"

namespace
{
const juce::Colour fondo { 0xff111315 };
const juce::Colour texto { 0xffd9dcdf };
const juce::Colour tenue { 0xff7d838a };
const juce::Colour acento { 0xffb9a27e };
}

Editor::Editor (Procesador& p)
    : AudioProcessorEditor (p),
      procesador (p),
      teclado (p.teclado(), juce::MidiKeyboardComponent::horizontalKeyboard)
{
    estilo.setColour (juce::Slider::rotarySliderFillColourId, acento);
    estilo.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff2a2e33));
    estilo.setColour (juce::Slider::thumbColourId, texto);
    estilo.setColour (juce::Slider::textBoxTextColourId, texto);
    estilo.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    estilo.setColour (juce::Label::textColourId, texto);
    setLookAndFeel (&estilo);

    for (size_t i = 0; i < perillas.size(); ++i)
    {
        const auto& d = ekaterina::descripcionesParametros[i];
        auto& perilla = perillas[i];
        perilla.slider.setDoubleClickReturnValue (true, d.rango.defecto);
        perilla.slider.setPopupDisplayEnabled (false, false, nullptr);
        perilla.enlace = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.estado(), d.id, perilla.slider);
        perilla.etiqueta.setText (juce::String::fromUTF8 (d.nombre), juce::dontSendNotification);
        perilla.etiqueta.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (perilla.slider);
        addAndMakeVisible (perilla.etiqueta);
    }

    estado.setColour (juce::Label::textColourId, tenue);
    estado.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (estado);

    teclado.setAvailableRange (21, 108);
    teclado.setOctaveForMiddleC (4);
    addAndMakeVisible (teclado);

    setResizable (true, true);
    setResizeLimits (640, 360, 1600, 900);
    setSize (860, 420);
    timerCallback();
    startTimerHz (4);
}

Editor::~Editor()
{
    setLookAndFeel (nullptr);
}

void Editor::timerCallback()
{
    estado.setText (procesador.estadoCarga(), juce::dontSendNotification);
}

void Editor::paint (juce::Graphics& g)
{
    g.fillAll (fondo);
    g.setColour (texto);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("Ekaterina", 24, 16, 300, 30, juce::Justification::centredLeft);
    g.setColour (tenue);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (Procesador::nombrePreset, 24, 44, 300, 20, juce::Justification::centredLeft);
}

void Editor::resized()
{
    auto area = getLocalBounds().reduced (24, 16);
    auto cabecera = area.removeFromTop (52);
    estado.setBounds (cabecera.removeFromRight (cabecera.getWidth() / 2));

    const int teclasBlancas = 52;
    teclado.setBounds (area.removeFromBottom (juce::jlimit (90, 180, area.getHeight() / 3)));
    teclado.setKeyWidth (float (teclado.getWidth()) / float (teclasBlancas));
    area.removeFromBottom (12);

    const int lado = juce::jmin (150, area.getWidth() / int (perillas.size()) - 12, area.getHeight() - 22 - 26);
    const int altoCelda = 22 + lado + 26;
    auto fila = area.withSizeKeepingCentre (area.getWidth(), altoCelda);
    const int ancho = fila.getWidth() / int (perillas.size());
    for (auto& perilla : perillas)
    {
        auto celda = fila.removeFromLeft (ancho);
        auto columna = celda.withSizeKeepingCentre (juce::jmax (lado, 90), altoCelda);
        perilla.etiqueta.setBounds (columna.removeFromTop (22));
        perilla.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, columna.getWidth(), 22);
        perilla.slider.setBounds (columna);
    }
}
