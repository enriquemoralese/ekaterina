juce_add_console_app(ekaterina_plugin_tests PRODUCT_NAME "ekaterina-plugin-tests")
target_sources(ekaterina_plugin_tests PRIVATE main.cpp ${CMAKE_SOURCE_DIR}/plugin/Processor.cpp ${CMAKE_SOURCE_DIR}/plugin/Theme.cpp ${CMAKE_SOURCE_DIR}/plugin/Steps.cpp ${CMAKE_SOURCE_DIR}/plugin/LfoEditor.cpp ${CMAKE_SOURCE_DIR}/plugin/EqPage.cpp ${CMAKE_SOURCE_DIR}/plugin/MovesPage.cpp ${CMAKE_SOURCE_DIR}/plugin/Settings.cpp ${CMAKE_SOURCE_DIR}/plugin/Editor.cpp ${CMAKE_SOURCE_DIR}/plugin/Eclipse.cpp ${CMAKE_SOURCE_DIR}/plugin/Widgets.cpp
    ${CMAKE_SOURCE_DIR}/plugin/Pages.cpp ${CMAKE_SOURCE_DIR}/plugin/Samples.cpp ${CMAKE_SOURCE_DIR}/plugin/UserSounds.cpp)
target_include_directories(ekaterina_plugin_tests PRIVATE ${CMAKE_SOURCE_DIR}/plugin)
target_compile_definitions(ekaterina_plugin_tests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="Ekaterina")
target_link_libraries(ekaterina_plugin_tests PRIVATE ekaterina_loading juce::juce_audio_utils juce::juce_recommended_config_flags)
