cmake_minimum_required(VERSION 3.20)
project(CollabPlugin VERSION 0.1.0 LANGUAGES C CXX)

# JUCE 路径（按你的实际位置）
set(JUCE_DIR "$ENV{HOME}/dev/JUCE")
add_subdirectory(${JUCE_DIR} JUCE)

# （可选）外部 VST3 SDK 路径
if(DEFINED ENV{VST3_SDK_DIR})
  set(VST3_SDK_DIR $ENV{VST3_SDK_DIR})
endif()

# 仅在 macOS 本机构建时的设置
if(APPLE)
  # 安装到系统 VST3 目录（谨慎：可能需要权限）
  set(VST3_COPY_DIR "/Library/Audio/Plug-Ins/VST3")
  # 通用二进制（arm64 + x86_64）
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()

# 1) 定义插件目标（必须在 target_* 之前）
juce_add_plugin(CollabPlugin
    COMPANY_NAME "Kaiyang"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD TRUE           # Windows 目标稍后关闭
    PLUGIN_MANUFACTURER_CODE Juce
    PLUGIN_CODE CoLA
    FORMATS VST3
    PRODUCT_NAME "CollabPlugin"
)

# 2) 源文件
target_sources(CollabPlugin PRIVATE
    JucePluginMain.cpp
    LanDiscovery.cpp
    AudioRingBuffer.cpp
    UdpAudio.cpp
    TcpCtrl.cpp            # 如需 TCP 片段传输时再打开
    AudioRingBuffer.cpp
    # GhostPreview.cpp       # 如有实现再加入
)

target_compile_features(CollabPlugin PRIVATE cxx_std_17)

# 3) 统一的编译定义（去掉重复）
target_compile_definitions(CollabPlugin PRIVATE
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_FORCE_USE_LEGACY_PARAM_IDS=0
)

# 4) 链接库（Windows 专用库用生成器表达式，避免在 mac 上报错）
target_link_libraries(CollabPlugin PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
    Threads::Threads
    $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Windows>:ws2_32>
    $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Windows>:iphlpapi>
)

# 线程库
find_package(Threads REQUIRED)

# 5) Windows 目标时，关闭自动拷贝（不需要在 mac 的用户/系统目录安装）
if (CMAKE_SYSTEM_NAME STREQUAL "Windows")
  set_target_properties(CollabPlugin PROPERTIES JUCE_COPY_PLUGIN_AFTER_BUILD OFF)
endif()
