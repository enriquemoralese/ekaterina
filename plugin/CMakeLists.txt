juce_add_plugin(Ekaterina
    COMPANY_NAME "Ekaterina"
    BUNDLE_ID "com.ekaterina.instrumento"
    PLUGIN_MANUFACTURER_CODE Ektr
    PLUGIN_CODE Ek01
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Ekaterina"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED FALSE)

target_sources(Ekaterina PRIVATE Processor.cpp Theme.cpp Steps.cpp LfoEditor.cpp EqPage.cpp MovesPage.cpp Settings.cpp Editor.cpp Eclipse.cpp Widgets.cpp Pages.cpp Samples.cpp UserSounds.cpp)
target_compile_definitions(Ekaterina PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Ekaterina
    PRIVATE
        ekaterina_loading
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
