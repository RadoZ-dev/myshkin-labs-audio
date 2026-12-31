cmake_minimum_required(VERSION 3.22)
project(Sonya VERSION 0.1.0 LANGUAGES C CXX)

# Shared JUCE + Myshkin Labs branding setup (also works when this folder is built on its own)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MyshkinDependencies.cmake)

juce_add_plugin(Sonya
    VERSION 0.1.0
    PRODUCT_NAME "Sonya"
    COMPANY_NAME "Myshkin Labs"
    COMPANY_WEBSITE "https://www.myshkinlabs.dev"
    BUNDLE_ID dev.myshkinlabs.sonya
    PLUGIN_MANUFACTURER_CODE Mysh
    PLUGIN_CODE Snya
    DESCRIPTION "Dynamic resonance suppressor: calms harsh and ringing frequencies, only while they stick out"
    FORMATS VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx
    ICON_BIG Resources/icon.png
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Sonya PRIVATE
    Source/Suppressor.cpp
    Source/Plugin.cpp
    Source/Editor.cpp
    ../shared/plugin/MyshkinPlugin.cpp
    ../shared/plugin/StandaloneApp.cpp)

target_compile_definitions(Sonya PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(WIN32)
    target_compile_definitions(Sonya PUBLIC JUCE_ASIO=1 JUCE_WASAPI=1)
endif()

target_link_libraries(Sonya
    PRIVATE
        MyshkinBrand
        juce::juce_audio_utils
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

target_include_directories(Sonya PRIVATE Source ../shared/plugin)     # Source/ProductName.h for the branding
