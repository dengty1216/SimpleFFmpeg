#pragma once

// ============================================================================
// 只做「前置声明」，不 include 任何 FFmpeg 头文件。
//
// 用途：media 层的公开头文件（Demuxer.h / VideoDecoder.h / Packet.h）需要
// 在成员或函数签名里出现 FFmpeg 的结构体指针，但又不能把 FFmpeg 头文件带进来
// （否则宏会污染所有包含者）。指针指向不完整类型是合法的，所以这里只声明名字。
//
// 注意：本文件没有 PLAYER_MEDIA_INTERNAL 守卫 —— 因为它只声明名字，
// 不引入任何宏和实现，被上层包含也没有危害。真正危险的 FfmpegCommon.h 才有守卫。
// ============================================================================

extern "C" {
struct AVFormatContext;
struct AVCodecContext;
struct AVCodecParameters;
struct AVPacket;
struct AVFrame;
struct SwsContext;
}
