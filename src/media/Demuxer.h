#pragma once

#include "core/MediaTypes.h"
#include "media/detail/FfmpegForward.h"

#include <cstdint>
#include <string>

namespace player::media {

class Packet;

// 解封装器：打开容器、提供流信息、逐包读取。
// 对外只暴露 core::MediaInfo 和自己的 Packet，不出现任何 FFmpeg 类型。
class Demuxer {
public:
    Demuxer();
    ~Demuxer();

    Demuxer(const Demuxer&) = delete;
    Demuxer& operator=(const Demuxer&) = delete;

    // 打开文件并读取流信息。失败时 error 带 FFmpeg 原始错误文本。
    bool open(const std::string& path, std::string& error);
    void close();
    bool isOpen() const { return m_format != nullptr; }

    const core::MediaInfo& info() const { return m_info; }

    // 读一个包：1 = 读到，0 = 文件结束，-1 = 出错
    int readPacket(Packet& packet);

private:
    // 同模块内的解码器需要拿到原生上下文去取 codecpar；
    // 用 friend + 私有访问器，避免把 AVPacket/AVFormatContext 暴露成公开 API。
    friend class VideoDecoder;
    AVFormatContext* native() const { return m_format; }

    void buildMediaInfo(const std::string& path);

    AVFormatContext* m_format = nullptr;
    core::MediaInfo  m_info;
};

}  // namespace player::media
