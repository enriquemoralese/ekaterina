#include "Editor.h"
#include "Processor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <iostream>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2)
    {
        std::cerr << "usage: ekaterina-capture output_folder [WIDTHxHEIGHT ...]" << std::endl;
        return 1;
    }
    const juce::File folder = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    folder.createDirectory();

    juce::StringArray sizes;
    for (int i = 2; i < argc; ++i)
        sizes.add (argv[i]);
    if (sizes.isEmpty())
        sizes.addArray ({ "640x360", "860x420", "1280x620", "1600x900" });

    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    const auto limit = juce::Time::getMillisecondCounter() + 20000;
    while (processor.loadStatus().startsWith ("Loading") && juce::Time::getMillisecondCounter() < limit)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    for (const auto& s : sizes)
    {
        const int width = s.upToFirstOccurrenceOf ("x", false, false).getIntValue();
        const int height = s.fromFirstOccurrenceOf ("x", false, false).getIntValue();
        editor->setSize (width, height);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        const auto file = folder.getChildFile ("editor_" + s + ".png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        if (! out.openedOk() || ! png.writeImageToStream (image, out))
        {
            std::cerr << "could not write " << file.getFullPathName() << std::endl;
            return 1;
        }
        std::cout << file.getFullPathName() << " (" << editor->getWidth() << "x" << editor->getHeight() << ")" << std::endl;
    }
    std::cout << "status: " << processor.loadStatus() << std::endl;
    return 0;
}
