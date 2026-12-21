cmake_minimum_required(VERSION 3.21)

project(SimpleFFmpeg VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 构建产物统一放 build/bin、build/lib，源码目录保持干净
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(MSVC)
    # /utf-8: FFmpeg 头文件注释是 UTF-8，避免 C4819 刷屏
    add_compile_options(/utf-8 /W4 /permissive-)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(FfmpegSdk)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

# ----------------------------------------------------------------- 核心层
# 纯 C++、零依赖：不含 Qt，也不含 FFmpeg。S3 会把队列与时钟加进来。
add_library(player_core INTERFACE)
target_include_directories(player_core INTERFACE "${CMAKE_SOURCE_DIR}/src")

# ---------------------------------------------------------------- 媒体层
# 全工程唯一允许看见 FFmpeg 头文件的模块。
# PLAYER_MEDIA_INTERNAL 是本 target 专属宏，detail/FfmpegCommon.h 用它做守卫，
# 其他模块一旦包含内部头会直接编译失败。
add_library(player_media STATIC
    src/media/FfmpegRuntime.cpp
    src/media/FfmpegRuntime.h
    src/media/Packet.cpp
    src/media/Packet.h
    src/media/Demuxer.cpp
    src/media/Demuxer.h
    src/media/VideoDecoder.cpp
    src/media/VideoDecoder.h
    src/media/detail/FfmpegCommon.h
    src/media/detail/FfmpegForward.h
)
target_include_directories(player_media PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(player_media PRIVATE PLAYER_MEDIA_INTERNAL=1)
# PRIVATE：FFmpeg 的包含路径与导入库不外传给任何上层模块
target_link_libraries(player_media PRIVATE ffmpeg::sdk player_core)

# ------------------------------------------------------------------ 应用层
# 播放驱动与命令行验证。依赖 Qt Core/Gui，但不依赖任何界面控件。
add_library(player_app STATIC
    src/app/PlayerController.cpp
    src/app/PlayerController.h
    src/app/ProbeRunner.cpp
    src/app/ProbeRunner.h
    src/core/BoundedQueue.h
)
target_include_directories(player_app PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(player_app PUBLIC Qt6::Core Qt6::Gui player_media)

# ------------------------------------------------------------------- UI 层
# 只依赖 player_media 的公开头文件，看不到 FFmpeg。
# player_app 以 PRIVATE 方式链接：界面头文件里只出现前向声明。
add_library(player_ui STATIC
    src/ui/MainWindow.cpp
    src/ui/MainWindow.h
    src/ui/VideoWidget.cpp
    src/ui/VideoWidget.h
)
target_include_directories(player_ui PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(player_ui PUBLIC Qt6::Widgets player_media PRIVATE player_app)

# -------------------------------------------------------------- 可执行文件
add_executable(player
    src/main.cpp
)
target_link_libraries(player PRIVATE player_ui player_app)

# 调试期不复制 129 MiB 的 DLL，改为把 SDK 的 bin 注入调试环境的 PATH
if(MSVC)
    set_target_properties(player PROPERTIES
        VS_DEBUGGER_ENVIRONMENT "PATH=${FFMPEG_BIN_DIR};%PATH%"
        VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

# F5 调试时传给 player.exe 的参数，空值表示照旧启动窗口。
# 用法：命令行 -DPLAYER_DEBUG_ARGS="--probe ..."，
#       或在 VS 的 CMake 设置里改 PLAYER_DEBUG_ARGS 缓存项，F5 直接进命令行模式。
set(PLAYER_DEBUG_ARGS "" CACHE STRING "F5 调试时传给 player.exe 的命令行参数")
if(MSVC)
    set_target_properties(player PROPERTIES
        VS_DEBUGGER_COMMAND_ARGUMENTS "${PLAYER_DEBUG_ARGS}")
endif()
