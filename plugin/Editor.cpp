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
        perilla.slider.setTextValueSuffix (juce::String (d.unidad).isEmpty() ? juce::String() : " " + juce::String (d.unidad));
        perilla.slider.setNumDecimalPlacesToDisplay (d.rango.maximo > 100.0f ? 0 : 2);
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
    teclado.setKeyWidth (16.0f);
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

    teclado.setBounds (area.removeFromBottom (juce::jmax (90, area.getHeight() / 3)));
    area.removeFromBottom (12);

    const int ancho = area.getWidth() / int (perillas.size());
    for (auto& perilla : perillas)
    {
        auto celda = area.removeFromLeft (ancho).reduced (6, 0);
        perilla.etiqueta.setBounds (celda.removeFromTop (22));
        perilla.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, celda.getWidth(), 22);
        perilla.slider.setBounds (celda);
    }
}
