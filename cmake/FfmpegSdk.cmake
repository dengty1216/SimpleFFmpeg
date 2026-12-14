# 把 thirdparty 下的 FFmpeg 预编译包封装成一个可复用的 CMake 目标
# 使用方只需 target_link_libraries(xxx PRIVATE ffmpeg::sdk)

set(FFMPEG_SDK_ROOT
    "${CMAKE_SOURCE_DIR}/thirdparty/ffmpeg-9.1-full_build-shared"
    CACHE PATH "FFmpeg SDK 根目录，内部应包含 include/ lib/ bin/")

set(FFMPEG_INCLUDE_DIR "${FFMPEG_SDK_ROOT}/include")
set(FFMPEG_LIB_DIR     "${FFMPEG_SDK_ROOT}/lib")
set(FFMPEG_BIN_DIR     "${FFMPEG_SDK_ROOT}/bin")

if(NOT EXISTS "${FFMPEG_INCLUDE_DIR}/libavcodec/avcodec.h")
    message(FATAL_ERROR
        "未找到 FFmpeg SDK：${FFMPEG_SDK_ROOT}\n"
        "请确认 thirdparty/ffmpeg-9.1-full_build-shared/include/ 存在，"
        "或用 -DFFMPEG_SDK_ROOT=<路径> 指定。")
endif()

add_library(ffmpeg_sdk INTERFACE)
add_library(ffmpeg::sdk ALIAS ffmpeg_sdk)

target_include_directories(ffmpeg_sdk INTERFACE "${FFMPEG_INCLUDE_DIR}")

# 只链接本项目用得到的 5 个库，不含 avdevice / avfilter
target_link_libraries(ffmpeg_sdk INTERFACE
    "${FFMPEG_LIB_DIR}/avformat.lib"
    "${FFMPEG_LIB_DIR}/avcodec.lib"
    "${FFMPEG_LIB_DIR}/swscale.lib"
    "${FFMPEG_LIB_DIR}/swresample.lib"
    "${FFMPEG_LIB_DIR}/avutil.lib"
)

message(STATUS "FFmpeg SDK: ${FFMPEG_SDK_ROOT}")
