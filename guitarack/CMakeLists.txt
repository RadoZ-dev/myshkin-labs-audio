cmake_minimum_required(VERSION 3.22)
project(GuitaRack VERSION 0.12.0 LANGUAGES C CXX)

# Shared JUCE + Myshkin Labs branding setup (also works when this folder is built on its own)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MyshkinDependencies.cmake)

# One codebase, two products: the VST3 plugin (for Ableton) and the standalone app.
juce_add_plugin(GuitaRack
    VERSION 0.12.0
    PRODUCT_NAME "GuitaRack"
    COMPANY_NAME "Myshkin Labs"
    COMPANY_WEBSITE "https://www.myshkinlabs.dev"
    BUNDLE_ID dev.myshkinlabs.guitarack
    PLUGIN_MANUFACTURER_CODE Mysh
    PLUGIN_CODE GtRk
    DESCRIPTION "Guitar effects rack: always-on input, switchable presets, always-on output"
    FORMATS VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx
    ICON_BIG Resources/icon.png
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(GuitaRack PRIVATE
    Source/Engine.cpp
    Source/SessionRecorder.cpp
    Source/StepSequencer.cpp
    Source/KnobText.cpp
    Source/SequencerPanel.cpp
    Source/MainComponent.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/StandaloneApp.cpp)

target_compile_definitions(GuitaRack PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    $<$<PLATFORM_ID:Windows>:JUCE_ASIO=1>
    $<$<PLATFORM_ID:Windows>:JUCE_WASAPI=1>)

target_link_libraries(GuitaRack
    PRIVATE
        MyshkinBrand
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

target_include_directories(GuitaRack PRIVATE Source     # Source/ProductName.h for the branding
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/tempolink)
