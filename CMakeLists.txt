cmake_minimum_required(VERSION 3.20)
project(CollabPlugin VERSION 0.1.0)

# JUCE 路径（假设 JUCE 在 ~/dev/JUCE）
set(JUCE_DIR "$ENV{HOME}/dev/JUCE")
add_subdirectory(${JUCE_DIR} JUCE)

# VST3 SDK 路径
if(DEFINED ENV{VST3_SDK_DIR})
  set(VST3_SDK_DIR $ENV{VST3_SDK_DIR})
endif()

if (CMAKE_SYSTEM_NAME STREQUAL "Windows")
  target_link_libraries(CollabPlugin PRIVATE ws2_32 iphlpapi)
endif()

set(VST3_COPY_DIR "/Library/Audio/Plug-Ins/VST3")

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")

juce_add_plugin(CollabPlugin
    COMPANY_NAME "Kaiyang"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD TRUE
    PLUGIN_MANUFACTURER_CODE Juce
    PLUGIN_CODE CoLA
    FORMATS VST3
    PRODUCT_NAME "CollabPlugin")

target_sources(CollabPlugin PRIVATE
    JucePluginMain.cpp
    LanDiscovery.cpp
    AudioRingBuffer.cpp
    UdpAudio.cpp
)

target_compile_features(CollabPlugin PRIVATE cxx_std_17)

target_compile_definitions(CollabPlugin PRIVATE
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_FORCE_USE_LEGACY_PARAM_IDS=0
)

target_link_libraries(CollabPlugin PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# 线程库
find_package(Threads REQUIRED)

target_compile_definitions(CollabPlugin PRIVATE
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_FORCE_USE_LEGACY_PARAM_IDS=0
)

target_link_libraries(CollabPlugin PRIVATE
    Threads::Threads
)