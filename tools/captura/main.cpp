#include "Editor.h"
#include "Procesador.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <iostream>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI iniciar;
    if (argc < 2)
    {
        std::cerr << "uso: ekaterina-captura carpeta_salida [ancho x alto ...]" << std::endl;
        return 1;
    }
    const juce::File carpeta = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    carpeta.createDirectory();

    juce::StringArray tamanos;
    for (int i = 2; i < argc; ++i)
        tamanos.add (argv[i]);
    if (tamanos.isEmpty())
        tamanos.addArray ({ "640x360", "860x420", "1280x620", "1600x900" });

    Procesador procesador;
    procesador.prepareToPlay (48000.0, 256);
    const auto limite = juce::Time::getMillisecondCounter() + 20000;
    while (procesador.estadoCarga().startsWith ("Cargando") && juce::Time::getMillisecondCounter() < limite)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

    std::unique_ptr<juce::AudioProcessorEditor> editor (procesador.createEditor());
    for (const auto& t : tamanos)
    {
        const int ancho = t.upToFirstOccurrenceOf ("x", false, false).getIntValue();
        const int alto = t.fromFirstOccurrenceOf ("x", false, false).getIntValue();
        editor->setSize (ancho, alto);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        const auto imagen = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        const auto archivo = carpeta.getChildFile ("editor_" + t + ".png");
        archivo.deleteFile();
        juce::FileOutputStream salida (archivo);
        juce::PNGImageFormat png;
        if (! salida.openedOk() || ! png.writeImageToStream (imagen, salida))
        {
            std::cerr << "no se pudo escribir " << archivo.getFullPathName() << std::endl;
            return 1;
        }
        std::cout << archivo.getFullPathName() << " (" << editor->getWidth() << "x" << editor->getHeight() << ")" << std::endl;
    }
    std::cout << "estado: " << procesador.estadoCarga() << std::endl;
    return 0;
}
