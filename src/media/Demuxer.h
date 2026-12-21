#pragma once

#include "core/MediaTypes.h"
#include "media/detail/FfmpegForward.h"

#include <cstdint>
#include <string>

namespace player::media {

class Packet;

// 读包结果：
//   Ok          —— 读到一个包
//   EndOfStream —— 文件/流已结束
//   TryAgain    —— 暂时没有数据（网络流常见；本地文件一般不会出现）
//   Error       —— 真出错，error 出参带原因
enum class ReadResult {
    Ok,
    EndOfStream,
    TryAgain,
    Error
};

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

    // 读一个包。非 Ok 时 error 可能带原因（EndOfStream/TryAgain 通常为空）
    ReadResult readPacket(Packet& packet, std::string& error);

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
