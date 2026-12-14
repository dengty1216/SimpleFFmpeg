#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace player::core {

// 有理数（帧率、时间基都用它）。不依赖 FFmpeg 的 AVRational。
struct Rational {
    int num = 0;
    int den = 1;

    double toDouble() const { return den != 0 ? static_cast<double>(num) / den : 0.0; }
};

// 单个流的信息。字段全部是标准库类型，故意不出现 AVStream / AVCodecParameters。
struct StreamInfo {
    int         index = -1;
    bool        isVideo = false;
    bool        isAudio = false;
    std::string codecName;
    std::string codecLongName;

    // 仅视频有效
    int         width = 0;
    int         height = 0;
    Rational    frameRate;
    std::string pixelFormat;

    // 时间
    Rational         timeBase;      // 该流的时间基，PTS 乘它才是秒
    std::int64_t     durationUs = 0;
};

// 一个媒体文件整体的信息
struct MediaInfo {
    std::string              path;
    std::string              formatName;
    std::string              formatLongName;
    std::int64_t             durationUs = 0;
    std::int64_t             bitRate = 0;
    std::vector<StreamInfo>  streams;
    int                      videoStreamIndex = -1;
    int                      audioStreamIndex = -1;
};

// 解码产出的一帧：RGBA 像素，可直接构造 QImage，无需再经手 FFmpeg 类型。
struct FrameInfo {
    int                          width = 0;
    int                          height = 0;
    std::int64_t                 ptsUs = 0;   // 显示时间戳，单位微秒
    int                          stride = 0;  // 每行字节数
    std::vector<std::uint8_t>    rgba;
};

}  // namespace player::core
