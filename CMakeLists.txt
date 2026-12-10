cmake_minimum_required(VERSION 3.22)

project(ArrangeMix VERSION 1.0.0 LANGUAGES CXX)

# CI passes -DARRANGEMIX_COPY_PLUGIN=OFF to keep build trees relocatable.
option(ARRANGEMIX_COPY_PLUGIN "Install built plugins into the user plugin folders after building" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Point this at a JUCE checkout (git submodule, CI clone, or -DJUCE_PATH=/path/to/JUCE)
if(NOT DEFINED JUCE_PATH)
    set(JUCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
endif()

if(NOT EXISTS "${JUCE_PATH}/CMakeLists.txt")
    message(FATAL_ERROR
        "JUCE was not found at '${JUCE_PATH}'.\n"
        "Clone it first:  git clone --depth 1 https://github.com/juce-framework/JUCE.git JUCE\n"
        "or configure with -DJUCE_PATH=/path/to/JUCE")
endif()

add_subdirectory(${JUCE_PATH} JUCE)

#==============================================================================
# Shared code: the lock-free shared-memory song bus + the song composer
#==============================================================================
add_library(ArrangeMixCommon STATIC
    Source/Common/SharedMemoryBus.cpp
    Source/Common/SongComposer.cpp
)

target_include_directories(ArrangeMixCommon PUBLIC Source)

target_link_libraries(ArrangeMixCommon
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
# ArrangeMix Master - sits on an empty channel, analyses every connected Slave
#==============================================================================
juce_add_plugin(ArrangeMixMaster
    COMPANY_NAME              "ArrangeMix"
    PLUGIN_MANUFACTURER_CODE  ARMX
    PLUGIN_CODE               ARx1
    PLUGIN_NAME               "ArrangeMix Master"
    PRODUCT_NAME              "ArrangeMix Master"
    BUNDLE_ID                 "com.arrangemix.master"
    FORMATS                   VST3
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         TRUE
    IS_MIDI_EFFECT            FALSE
    COPY_PLUGIN_AFTER_BUILD   ${ARRANGEMIX_COPY_PLUGIN}
)

target_sources(ArrangeMixMaster PRIVATE
    Source/Master/MasterProcessor.cpp
    Source/Master/MasterEditor.cpp
)

target_include_directories(ArrangeMixMaster PRIVATE Source)

target_link_libraries(ArrangeMixMaster
    PRIVATE
        ArrangeMixCommon
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_generate_juce_header(ArrangeMixMaster)

#==============================================================================
# ArrangeMix Slave - one instance per song channel (audio, MIDI or master bus)
#==============================================================================
juce_add_plugin(ArrangeMixSlave
    COMPANY_NAME              "ArrangeMix"
    PLUGIN_MANUFACTURER_CODE  ARMX
    PLUGIN_CODE               ARs1
    PLUGIN_NAME               "ArrangeMix Slave"
    PRODUCT_NAME              "ArrangeMix Slave"
    BUNDLE_ID                 "com.arrangemix.slave"
    FORMATS                   VST3
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         TRUE
    IS_MIDI_EFFECT            FALSE
    COPY_PLUGIN_AFTER_BUILD   ${ARRANGEMIX_COPY_PLUGIN}
)

target_sources(ArrangeMixSlave PRIVATE
    Source/Slave/SlaveProcessor.cpp
    Source/Slave/SlaveEditor.cpp
)

target_include_directories(ArrangeMixSlave PRIVATE Source)

target_link_libraries(ArrangeMixSlave
    PRIVATE
        ArrangeMixCommon
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_generate_juce_header(ArrangeMixSlave)
