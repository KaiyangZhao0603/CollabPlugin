# 交叉到 Windows x86_64 (使用 llvm-mingw 的 Clang/LLD)
# 修改 LLVM_MINGW_ROOT 为你的 llvm-mingw 根目录（见第0步）
if(NOT DEFINED LLVM_MINGW_ROOT)
  # 默认按软链放置：~/dev/tools/llvm-mingw
  set(LLVM_MINGW_ROOT "$ENV{HOME}/dev/tools/llvm-mingw-20250709-ucrt-macos-universal" CACHE PATH "Path to llvm-mingw root")
endif()

# 目标系统
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

# 工具三元组
set(TRIPLE x86_64-w64-mingw32)

# 指定编译器/资源编译器
set(CMAKE_C_COMPILER   "${LLVM_MINGW_ROOT}/bin/${TRIPLE}-clang")
set(CMAKE_CXX_COMPILER "${LLVM_MINGW_ROOT}/bin/${TRIPLE}-clang++")
set(CMAKE_RC_COMPILER  "${LLVM_MINGW_ROOT}/bin/${TRIPLE}-windres")

# 优先在交叉根里找库/头
set(CMAKE_FIND_ROOT_PATH
    "${LLVM_MINGW_ROOT}/${TRIPLE}"
    "${LLVM_MINGW_ROOT}"
)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

# 推荐使用 lld（llvm 链接器），速度快
set(CMAKE_C_FLAGS_INIT   "-fuse-ld=lld")
set(CMAKE_CXX_FLAGS_INIT "-fuse-ld=lld")

# 交叉构建时不做 macOS 的安装/签名动作
set(JUCE_COPY_PLUGIN_AFTER_BUILD OFF CACHE BOOL "")
# （如你在 CMake 里有自定义 post-build 安装到 ~/Library/Audio/Plug-Ins/VST3，也应在 Windows 目标关闭）
