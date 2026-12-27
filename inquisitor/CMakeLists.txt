cmake_minimum_required(VERSION 3.22)
project(GrandInquisitor VERSION 0.1.0 LANGUAGES C CXX)

# Shared JUCE + Myshkin Labs branding setup (also works when this folder is built on its own)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MyshkinDependencies.cmake)

juce_add_plugin(GrandInquisitor
    VERSION 0.1.0
    PRODUCT_NAME "GrandInquisitor"
    COMPANY_NAME "Myshkin Labs"
    COMPANY_WEBSITE "https://www.myshkinlabs.dev"
    BUNDLE_ID dev.myshkinlabs.inquisitor
    PLUGIN_MANUFACTURER_CODE Mysh
    PLUGIN_CODE Inqu
    DESCRIPTION "Vocoder: your voice shapes the guitar, a synth or a chord"
    FORMATS VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx
    ICON_BIG Resources/icon.png
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(GrandInquisitor PRIVATE
    Source/Vocoder.cpp
    Source/Plugin.cpp
    ../shared/plugin/MyshkinPlugin.cpp
    ../shared/plugin/StandaloneApp.cpp
    ../shared/tracking/TrackEngine.cpp)

target_compile_definitions(GrandInquisitor PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(WIN32)
    target_compile_definitions(GrandInquisitor PUBLIC JUCE_ASIO=1 JUCE_WASAPI=1)
endif()

target_link_libraries(GrandInquisitor
    PRIVATE
        MyshkinBrand
        juce::juce_audio_utils
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

target_include_directories(GrandInquisitor PRIVATE Source ../shared/plugin ../shared/tracking)     # Source/ProductName.h for the branding
