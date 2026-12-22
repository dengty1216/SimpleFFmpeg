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
    bool             hasDuration = false;   // false 表示容器未提供有效时长
};

// 一个媒体文件整体的信息
struct MediaInfo {
    std::string              path;
    std::string              formatName;
    std::string              formatLongName;
    std::int64_t             durationUs = 0;
    bool                     hasDuration = false;   // false 表示容器未提供有效时长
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
    // 源帧可能没有 PTS（AV_NOPTS_VALUE）。此时 ptsUs 无意义，必须靠这个标志判断，
    // 不能用 ptsUs == 0 或负数来推断，因为 0 是合法时间戳、负数也是合法值域。
    bool                         hasPts = false;
    int                          stride = 0;  // 每行字节数
    std::vector<std::uint8_t>    rgba;
};

}  // namespace player::core
