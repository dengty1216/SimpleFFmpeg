#pragma once

#include "media/detail/FfmpegForward.h"

#include <cstdint>
#include <memory>

namespace player::media {

// 一个压缩数据包（相当于 AVPacket 的 RAII 外壳）。
//
// 为什么需要它：
//   AVPacket 是 FFmpeg 类型，不能让队列、UI、core 层看到。
//   所以用 pImpl 把它整个藏进 .cpp，对外只暴露 streamIndex() / pts() 这类查询。
//   将来 S3 的多线程队列里搬的就是这个对象，跨线程也不需要知道 FFmpeg 存在。
//
// 语义：只能移动，不能拷贝 —— 底层持有一块由 FFmpeg 管理的引用计数缓冲，
//       拷贝会导致双重释放，移动则是转移所有权。
class Packet {
public:
    // 不抛异常；分配失败时对象仍可构造，用 isValid() 判断
    Packet() noexcept;
    ~Packet();

    Packet(Packet&& other) noexcept;
    Packet& operator=(Packet&& other) noexcept;

    Packet(const Packet&) = delete;
    Packet& operator=(const Packet&) = delete;

    bool         isValid() const;      // 内部 AVPacket 是否分配成功
    int          streamIndex() const;  // 属于哪个流（-1 表示无效）
    std::int64_t pts() const;          // 原始时间基下的 pts
    std::int64_t dts() const;
    std::int64_t size() const;         // 压缩数据字节数

    // 释放内部缓冲，但对象本身仍可复用（下一轮 av_read_frame 会重新填充）
    void reset();

private:
    // 只允许同模块的两个类直接拿到 AVPacket*，其余代码一概不行
    friend class Demuxer;
    friend class VideoDecoder;

    AVPacket* native() const;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace player::media
