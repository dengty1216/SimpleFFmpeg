#pragma once

// ============================================================================
// 内部实现头 —— 不属于 player::media 的公开接口
//
// 只在 src/media/*.cpp 中使用，集中处理 FFmpeg 头文件的 extern "C" 与告警压制。
// 其他模块（ui / core / platform）禁止直接包含本文件。
// ============================================================================

#ifndef PLAYER_MEDIA_INTERNAL
#  error "FfmpegCommon.h 仅供 player_media 内部实现使用。请通过 player::media 的公开接口访问，不要在 ui/core/platform 中直接包含。"
#endif

#ifdef _MSC_VER
#  pragma warning(push, 0)
#endif

// FFmpeg 是 C 库，必须用 extern "C" 包裹头文件，
// 否则 MSVC 下 C++ 名称修饰不一致会导致链接找不到符号。
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#ifdef _MSC_VER
#  pragma warning(pop)
#endif
