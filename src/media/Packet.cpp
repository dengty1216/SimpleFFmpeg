#include "media/Packet.h"

#include "media/detail/FfmpegCommon.h"

#include <new>
#include <utility>

namespace player::media {

// pImpl 的真正定义：只有本 .cpp 知道它长什么样
struct Packet::Impl {
    AVPacket* av = nullptr;

    ~Impl()
    {
        if (av) {
            av_packet_free(&av);   // 会把 av 置空，且内部先 unref
        }
    }
};

Packet::Packet() noexcept
{
    // 内存不足时不抛异常：m_impl 或 av 为空，isValid() 返回 false
    m_impl.reset(new (std::nothrow) Impl());
    if (!m_impl) {
        return;
    }
    m_impl->av = av_packet_alloc();
}

Packet::~Packet() = default;

// unique_ptr 的移动语义自动处理好「转移所有权 + 置空源对象」
Packet::Packet(Packet&& other) noexcept = default;
Packet& Packet::operator=(Packet&& other) noexcept = default;

AVPacket* Packet::native() const
{
    return m_impl ? m_impl->av : nullptr;
}

bool Packet::isValid() const
{
    return native() != nullptr;
}

int Packet::streamIndex() const
{
    const AVPacket* packet = native();
    return packet ? packet->stream_index : -1;
}

std::int64_t Packet::pts() const
{
    const AVPacket* packet = native();
    return packet ? packet->pts : 0;
}

std::int64_t Packet::dts() const
{
    const AVPacket* packet = native();
    return packet ? packet->dts : 0;
}

std::int64_t Packet::size() const
{
    const AVPacket* packet = native();
    return packet ? packet->size : 0;
}

void Packet::reset()
{
    if (AVPacket* packet = native()) {
        av_packet_unref(packet);
    }
}

}  // namespace player::media
