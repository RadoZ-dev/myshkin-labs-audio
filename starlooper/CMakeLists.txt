cmake_minimum_required(VERSION 3.22)
project(StarLooper VERSION 0.3.1 LANGUAGES C CXX)

# Shared JUCE + Myshkin Labs branding setup (also works when this folder is built on its own)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MyshkinDependencies.cmake)

juce_add_plugin(StarLooper
    VERSION 0.3.1
    PRODUCT_NAME "StarLooper"
    COMPANY_NAME "Myshkin Labs"
    COMPANY_WEBSITE "https://www.myshkinlabs.dev"
    BUNDLE_ID dev.myshkinlabs.starlooper
    PLUGIN_MANUFACTURER_CODE Mysh
    PLUGIN_CODE StLp
    DESCRIPTION "Three-track looper with presets, reverse and serial/chain playback"
    FORMATS VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx
    ICON_BIG Resources/icon.png
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(StarLooper PRIVATE
    Source/LooperEngine.cpp
    Source/LoopExport.cpp
    Source/PresetManager.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/StandaloneApp.cpp)

target_compile_definitions(StarLooper PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(WIN32)
    target_compile_definitions(StarLooper PUBLIC JUCE_ASIO=1 JUCE_WASAPI=1)
endif()

target_link_libraries(StarLooper
    PRIVATE
        MyshkinBrand
        juce::juce_audio_utils
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

target_include_directories(StarLooper PRIVATE Source     # Source/ProductName.h for the branding
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/tempolink)
