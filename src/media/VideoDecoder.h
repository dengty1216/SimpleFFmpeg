#pragma once

#include "core/MediaTypes.h"
#include "media/detail/FfmpegForward.h"

#include <string>
#include <vector>

namespace player::media {

class Demuxer;
class Packet;

enum class SendResult {
    Ok,           // 包已送入，产出帧已追加到 frames（可能 0 帧）
    EndOfStream,  // 解码器已结束
    Error
};

// H.264 软解 + 像素格式转换。
//
// 为什么要包一层：FFmpeg 的 send/receive 是"一次 send 可能吐多帧"的模型，
// 直接暴露给上层极易用错（只取一帧就丢数据）。这里把整个循环封装成一个调用，
// 上层拿到的永远是完整的 FrameInfo 列表。
class VideoDecoder {
public:
    VideoDecoder();
    ~VideoDecoder();

    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    // 打开解封装器里最好的视频流
    bool open(const Demuxer& demuxer, std::string& error);
    void close();
    bool isOpen() const { return m_codec != nullptr; }

    const core::StreamInfo& streamInfo() const { return m_stream; }

    // 送入一个压缩包，把所有能立刻解出的帧追加到 frames
    SendResult pushPacket(const Packet& packet,
                          std::vector<core::FrameInfo>& frames,
                          std::string& error);

    // 冲刷解码器（送空包），取出内部缓存的剩余帧。
    // 文件读完必须调用一次，否则最后几帧会丢。
    SendResult flush(std::vector<core::FrameInfo>& frames, std::string& error);

private:
    bool  drain(std::vector<core::FrameInfo>& frames, std::string& error);
    bool  convertToRgba(core::FrameInfo& out, std::string& error);

    AVCodecContext* m_codec = nullptr;
    SwsContext*     m_sws = nullptr;
    AVFrame*        m_frame = nullptr;
    core::StreamInfo m_stream;
};

}  // namespace player::media
