cmake_minimum_required(VERSION 3.22)

project(PlasticGen VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Point this at a JUCE checkout (git submodule, or -DJUCE_PATH=/path/to/JUCE)
if(NOT DEFINED JUCE_PATH)
    set(JUCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
endif()

add_subdirectory(${JUCE_PATH} JUCE)

#==============================================================================
# Shared code: the lock-free shared-memory song bus
#==============================================================================
add_library(PlasticGenCommon STATIC
    Source/Common/SharedMemoryBus.cpp
    Source/Common/SongComposer.cpp
)

target_include_directories(PlasticGenCommon PUBLIC Source)

target_link_libraries(PlasticGenCommon
    PUBLIC
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PRIVATE
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

#==============================================================================
# PlasticGen Master — sits on an empty channel, analyses every connected Slave
#==============================================================================
juce_add_plugin(PlasticGenMaster
    COMPANY_NAME              "PlasticGen"
    PLUGIN_MANUFACTURER_CODE  ARMX
    PLUGIN_CODE               ARx1
    PLUGIN_NAME               "PlasticGen Master"
    PRODUCT_NAME              "PlasticGen Master"
    BUNDLE_ID                 "com.plasticgen.master"
    FORMATS                   VST3
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         TRUE
    IS_MIDI_EFFECT            FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE
)

target_sources(PlasticGenMaster PRIVATE
    Source/Master/MasterProcessor.cpp
    Source/Master/MasterEditor.cpp
)

target_include_directories(PlasticGenMaster PRIVATE Source)

target_link_libraries(PlasticGenMaster
    PRIVATE
        PlasticGenCommon
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_generate_juce_header(PlasticGenMaster)

#==============================================================================
# PlasticGen Slave — one instance per song channel (audio, MIDI or master bus)
#==============================================================================
juce_add_plugin(PlasticGenSlave
    COMPANY_NAME              "PlasticGen"
    PLUGIN_MANUFACTURER_CODE  ARMX
    PLUGIN_CODE               ARs1
    PLUGIN_NAME               "PlasticGen Slave"
    PRODUCT_NAME              "PlasticGen Slave"
    BUNDLE_ID                 "com.plasticgen.slave"
    FORMATS                   VST3
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         TRUE
    IS_MIDI_EFFECT            FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE
)

target_sources(PlasticGenSlave PRIVATE
    Source/Slave/SlaveProcessor.cpp
    Source/Slave/SlaveEditor.cpp
)

target_include_directories(PlasticGenSlave PRIVATE Source)

target_link_libraries(PlasticGenSlave
    PRIVATE
        PlasticGenCommon
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_generate_juce_header(PlasticGenSlave)
