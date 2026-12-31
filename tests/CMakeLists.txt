# Test programs (cmake -B build -DMYSHKIN_BUILD_TESTS=ON, then ctest --test-dir build -C Release).
# The editor snapshots need a display; on a headless Linux box run them under xvfb-run.
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(TEST_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0)

# GuitaRack engine: routing, presets, MIDI learn, tempo, MIDI pass-through, StarLooper hosted inside
juce_add_console_app(RackTest VERSION 1.0.0)
target_sources(RackTest PRIVATE guitarack/rack_test.cpp ${ROOT}/guitarack/Source/Engine.cpp ${ROOT}/guitarack/Source/SessionRecorder.cpp ${ROOT}/guitarack/Source/StepSequencer.cpp ${ROOT}/guitarack/Source/KnobText.cpp ${ROOT}/guitarack/Source/SequencerPanel.cpp ${ROOT}/guitarack/Source/MainComponent.cpp)
target_include_directories(RackTest PRIVATE ${ROOT}/guitarack/Source ${ROOT}/shared/tempolink)
target_compile_definitions(RackTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 ${TEST_DEFS} JUCE_PLUGINHOST_VST3=1
    STARLOOPER_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:StarLooper_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    DEMONS_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:Demons_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    INQUISITOR_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:GrandInquisitor_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    NETOCHKA_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:Netochka_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    THUMBELINA_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:ThumbelinaTapePlayer_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    THEDOUBLE_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:TheDouble_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
target_link_libraries(RackTest PRIVATE juce::juce_audio_utils MyshkinBrand)
add_dependencies(RackTest StarLooper_VST3 TheDouble_VST3 GrandInquisitor_VST3 Netochka_VST3 Demons_VST3 ThumbelinaTapePlayer_VST3)
add_test(NAME guitarack COMMAND RackTest)

# GuitaRack.vst3 loaded the way a DAW does: Program Changes, mapped CCs, preset parameters, project recall
juce_add_console_app(RackHostTest VERSION 1.0.0)
target_sources(RackHostTest PRIVATE guitarack/host_test.cpp)
target_compile_definitions(RackHostTest PRIVATE ${TEST_DEFS} JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1
    GUITARACK_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:GuitaRack_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
target_link_libraries(RackHostTest PRIVATE juce::juce_audio_utils)
add_dependencies(RackHostTest GuitaRack_VST3)
add_test(NAME guitarack-in-a-daw COMMAND RackHostTest)

# Every other plugin loaded as the real VST3: Program Changes, footswitch CCs and pads the way a DAW sends them
set(DAW_PLUGINS StarLooper WhiteNights TheDouble Demons Aglaya TheGambler Brothers Netochka Raskol Prince GrandInquisitor Sonya ThumbelinaTapePlayer)
juce_add_console_app(DawTest VERSION 1.0.0)
target_sources(DawTest PRIVATE fx/daw_test.cpp)
foreach(P ${DAW_PLUGINS})
    list(APPEND DAW_PATHS "$<GENEX_EVAL:$<TARGET_PROPERTY:${P}_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
    add_dependencies(DawTest ${P}_VST3)
endforeach()
target_compile_definitions(DawTest PRIVATE ${TEST_DEFS} JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(DawTest PRIVATE juce::juce_audio_utils)
add_test(NAME every-plugin-in-a-daw COMMAND DawTest ${DAW_PATHS})

# StarLooper: engine (lengths, overdub, undo, reverse, serial/chain, quantize) + plugin (footswitches, presets, hold to clear)
juce_add_console_app(LooperTest VERSION 1.0.0)
target_sources(LooperTest PRIVATE starlooper/looper_test.cpp ${ROOT}/starlooper/Source/LooperEngine.cpp ${ROOT}/starlooper/Source/LoopExport.cpp
    ${ROOT}/starlooper/Source/PresetManager.cpp ${ROOT}/starlooper/Source/PluginProcessor.cpp ${ROOT}/starlooper/Source/PluginEditor.cpp)
target_include_directories(LooperTest PRIVATE ${ROOT}/starlooper/Source ${ROOT}/shared/tempolink)
target_compile_definitions(LooperTest PRIVATE ${TEST_DEFS})
target_link_libraries(LooperTest PRIVATE juce::juce_audio_utils MyshkinBrand)
add_test(NAME starlooper COMMAND LooperTest)

# White Nights: freeze engine (level, pitch, gliss, layers, modes, noise, CPU) + plugin
juce_add_console_app(FreezeEngineTest VERSION 1.0.0)
target_sources(FreezeEngineTest PRIVATE white-nights/freeze_engine_test.cpp ${ROOT}/white-nights/Source/FreezeEngine.cpp)
target_include_directories(FreezeEngineTest PRIVATE ${ROOT}/white-nights/Source)
target_compile_definitions(FreezeEngineTest PRIVATE ${TEST_DEFS})
target_link_libraries(FreezeEngineTest PRIVATE juce::juce_dsp juce::juce_audio_basics)
add_test(NAME white-nights-engine COMMAND FreezeEngineTest)

juce_add_console_app(FreezePluginTest VERSION 1.0.0)
target_sources(FreezePluginTest PRIVATE white-nights/freeze_plugin_test.cpp ${ROOT}/white-nights/Source/FreezeEngine.cpp
    ${ROOT}/white-nights/Source/PresetManager.cpp ${ROOT}/white-nights/Source/PluginProcessor.cpp ${ROOT}/white-nights/Source/PluginEditor.cpp)
target_include_directories(FreezePluginTest PRIVATE ${ROOT}/white-nights/Source)
target_compile_definitions(FreezePluginTest PRIVATE ${TEST_DEFS})
target_link_libraries(FreezePluginTest PRIVATE juce::juce_audio_utils juce::juce_dsp MyshkinBrand)
add_test(NAME white-nights-plugin COMMAND FreezePluginTest)

# The Double: tracking (every fret, three sample rates), velocity, hold, footswitches, presets
juce_add_console_app(DoubleTest VERSION 1.0.0)
target_sources(DoubleTest PRIVATE the-double/double_test.cpp ${ROOT}/shared/tracking/TrackEngine.cpp
    ${ROOT}/the-double/Source/PresetManager.cpp ${ROOT}/the-double/Source/PluginProcessor.cpp ${ROOT}/the-double/Source/PluginEditor.cpp)
target_include_directories(DoubleTest PRIVATE ${ROOT}/the-double/Source ${ROOT}/shared/tracking)
target_compile_definitions(DoubleTest PRIVATE ${TEST_DEFS})
target_link_libraries(DoubleTest PRIVATE juce::juce_audio_utils MyshkinBrand)
add_test(NAME the-double COMMAND DoubleTest)

# Every plugin on the shared base (shared/plugin): sound, timing, stability, and everything they share (shared/plugin)
foreach(P demons aglaya the-gambler brothers netochka raskol prince inquisitor sonya thumbelina)
    set(T FxTest_${P})
    juce_add_console_app(${T} VERSION 1.0.0)
    string(REPLACE "the-" "" SHORT ${P})
    target_sources(${T} PRIVATE fx/${SHORT}_test.cpp ${ROOT}/${P}/Source/Plugin.cpp ${ROOT}/shared/plugin/MyshkinPlugin.cpp ${ROOT}/shared/tracking/TrackEngine.cpp)
    target_include_directories(${T} PRIVATE ${ROOT}/${P}/Source ${ROOT}/shared/plugin ${ROOT}/shared/tracking)
    target_compile_definitions(${T} PRIVATE ${TEST_DEFS})
    target_link_libraries(${T} PRIVATE juce::juce_audio_utils MyshkinBrand)
    add_test(NAME ${P} COMMAND ${T})
endforeach()
target_sources(FxTest_demons PRIVATE ${ROOT}/demons/Source/RingEngine.cpp)
target_sources(FxTest_aglaya PRIVATE ${ROOT}/aglaya/Source/GrainEngine.cpp)
target_sources(FxTest_the-gambler PRIVATE ${ROOT}/the-gambler/Source/FilterBank.cpp)
target_sources(FxTest_brothers PRIVATE ${ROOT}/brothers/Source/TapeLoop.cpp)
target_sources(FxTest_netochka PRIVATE ${ROOT}/netochka/Source/Resonators.cpp)
target_sources(FxTest_raskol PRIVATE ${ROOT}/raskol/Source/SliceLooper.cpp)
target_sources(FxTest_prince PRIVATE ${ROOT}/prince/Source/Envelope.cpp)
target_sources(FxTest_inquisitor PRIVATE ${ROOT}/inquisitor/Source/Vocoder.cpp)
target_sources(FxTest_sonya PRIVATE ${ROOT}/sonya/Source/Suppressor.cpp ${ROOT}/sonya/Source/Editor.cpp)
target_sources(FxTest_thumbelina PRIVATE ${ROOT}/thumbelina/Source/Tape.cpp ${ROOT}/thumbelina/Source/Player.cpp ${ROOT}/thumbelina/Source/Editor.cpp)
target_compile_definitions(FxTest_thumbelina PRIVATE JUCE_USE_MP3AUDIOFORMAT=1)
