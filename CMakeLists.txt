cmake_minimum_required(VERSION 3.22)

project(Morpheme VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_subdirectory(JUCE)

juce_add_binary_data(MorphemeBinaryData
    SOURCES
        Resources/fonts/Inter-Regular.ttf
        Resources/fonts/Inter-Medium.ttf
        Resources/fonts/Inter-SemiBold.ttf
        Resources/fonts/Inter-Bold.ttf)

set(MORPHEME_CORE_SOURCES
    Source/dsp/Analyzer.cpp)

juce_add_plugin(Morpheme
    COMPANY_NAME "Morpheme Audio"
    COMPANY_WEBSITE ""
    BUNDLE_ID "audio.morpheme.vocalslicer"
    PLUGIN_MANUFACTURER_CODE Mrph
    PLUGIN_CODE Mrp1
    FORMATS VST3 Standalone
    PRODUCT_NAME "Morpheme"
    DESCRIPTION "Vocal slicer with syllable detection"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    COPY_PLUGIN_AFTER_BUILD FALSE)

# Same sources, built twice: the instrument, and a generator variant for hosts without
# MIDI instruments (Audacity: Generate menu). The generator plays the built-in sequencer.
juce_add_plugin(MorphemeGenerator
    COMPANY_NAME "Morpheme Audio"
    COMPANY_WEBSITE ""
    BUNDLE_ID "audio.morpheme.vocalslicer.generator"
    PLUGIN_MANUFACTURER_CODE Mrph
    PLUGIN_CODE Mrp2
    FORMATS VST3
    PRODUCT_NAME "Morpheme Generator"
    DESCRIPTION "Vocal slicer pattern generator"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Generator
    COPY_PLUGIN_AFTER_BUILD FALSE)

foreach(target Morpheme MorphemeGenerator)
    target_sources(${target} PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        ${MORPHEME_CORE_SOURCES})
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(${target}
        PRIVATE
            MorphemeBinaryData
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endforeach()
target_compile_definitions(MorphemeGenerator PUBLIC MORPHEME_GENERATOR=1)

# ---------------------------------------------------------------------------
# Offline test suite: slicing accuracy, click-free playback, pitch accuracy, CPU, state
juce_add_console_app(MorphemeOfflineTest PRODUCT_NAME "MorphemeOfflineTest")
target_sources(MorphemeOfflineTest PRIVATE Tests/OfflineTest.cpp ${MORPHEME_CORE_SOURCES})
target_include_directories(MorphemeOfflineTest PRIVATE Source)
target_compile_definitions(MorphemeOfflineTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
target_link_libraries(MorphemeOfflineTest PRIVATE
    juce::juce_audio_formats juce::juce_dsp
    juce::juce_recommended_config_flags)

# Editor snapshot tool (renders the GUI to PNG for review)
juce_add_gui_app(MorphemeSnapshot PRODUCT_NAME "MorphemeSnapshot")
target_sources(MorphemeSnapshot PRIVATE Tests/Snapshot.cpp)
target_include_directories(MorphemeSnapshot PRIVATE Source $<TARGET_PROPERTY:Morpheme,INCLUDE_DIRECTORIES>)
target_compile_definitions(MorphemeSnapshot PRIVATE $<TARGET_PROPERTY:Morpheme,COMPILE_DEFINITIONS> JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
target_link_libraries(MorphemeSnapshot PRIVATE Morpheme juce::juce_recommended_config_flags)
