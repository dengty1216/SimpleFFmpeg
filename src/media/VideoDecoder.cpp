#include "media/VideoDecoder.h"

#include "media/Demuxer.h"
#include "media/Packet.h"
#include "media/detail/FfmpegCommon.h"

#include <utility>

namespace player::media {
namespace {

std::string ffmpegErrorText(int code)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buffer, sizeof(buffer));
    return buffer;
}

}  // namespace

VideoDecoder::VideoDecoder() = default;

VideoDecoder::~VideoDecoder()
{
    close();
}

bool VideoDecoder::open(const Demuxer& demuxer, std::string& error)
{
    close();

    if (!demuxer.isOpen()) {
        error = "demuxer 尚未打开";
        return false;
    }

    AVFormatContext* format = demuxer.native();
    // 沿用 Demuxer 选出的视频流索引，避免把 attached_pic（封面图）当成可播放视频
    const int streamIndex = demuxer.info().videoStreamIndex;
    if (streamIndex < 0 || static_cast<unsigned int>(streamIndex) >= format->nb_streams) {
        error = "没有可用的视频流";
        return false;
    }

    const AVCodecParameters* parameters = format->streams[streamIndex]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(parameters->codec_id);
    if (!codec) {
        error = std::string("找不到解码器: ") + avcodec_get_name(parameters->codec_id);
        return false;
    }

    m_codec = avcodec_alloc_context3(codec);
    if (!m_codec) {
        error = "avcodec_alloc_context3 失败";
        return false;
    }

    // 顺序很重要：必须先把 codecpar 拷进上下文（含 SPS/PPS 等 extradata），再 open
    int ret = avcodec_parameters_to_context(m_codec, parameters);
    if (ret < 0) {
        error = "avcodec_parameters_to_context: " + ffmpegErrorText(ret);
        close();
        return false;
    }

    ret = avcodec_open2(m_codec, codec, nullptr);
    if (ret < 0) {
        error = "avcodec_open2: " + ffmpegErrorText(ret);
        close();
        return false;
    }

    m_frame = av_frame_alloc();
    if (!m_frame) {
        error = "av_frame_alloc 失败";
        close();
        return false;
    }

    // 从 Demuxer 已有的信息里取出这条流的描述（帧率、时间基等）
    for (const auto& info : demuxer.info().streams) {
        if (info.index == streamIndex) {
            m_stream = info;
            break;
        }
    }

    return true;
}

void VideoDecoder::close()
{
    if (m_frame) {
        av_frame_free(&m_frame);
    }
    if (m_sws) {
        sws_freeContext(m_sws);
        m_sws = nullptr;
    }
    if (m_codec) {
        // 注意：FFmpeg 9 已经没有 avcodec_close()，统一用 free_context
        avcodec_free_context(&m_codec);
    }
    m_stream = {};
}

SendResult VideoDecoder::pushPacket(const Packet& packet,
                                    std::vector<core::FrameInfo>& frames,
                                    std::string& error)
{
    if (!m_codec || !m_frame) {
        error = "解码器尚未打开";
        return SendResult::Error;
    }

    int ret = avcodec_send_packet(m_codec, packet.native());

    // EAGAIN 的含义是"输出缓冲还没取空"：先把已有的帧全部取走，再重送同一个包
    if (ret == AVERROR(EAGAIN)) {
        if (!drain(frames, error)) {
            return SendResult::Error;
        }
        ret = avcodec_send_packet(m_codec, packet.native());
    }

    if (ret == AVERROR_EOF) {
        return SendResult::EndOfStream;
    }
    if (ret < 0) {
        error = "avcodec_send_packet: " + ffmpegErrorText(ret);
        return SendResult::Error;
    }

    if (!drain(frames, error)) {
        return SendResult::Error;
    }
    return SendResult::Ok;
}

SendResult VideoDecoder::flush(std::vector<core::FrameInfo>& frames, std::string& error)
{
    if (!m_codec || !m_frame) {
        error = "解码器尚未打开";
        return SendResult::Error;
    }

    // 送 nullptr 是 FFmpeg 约定的"没有更多输入了"
    const int ret = avcodec_send_packet(m_codec, nullptr);
    if (ret < 0 && ret != AVERROR_EOF) {
        error = "avcodec_send_packet(flush): " + ffmpegErrorText(ret);
        return SendResult::Error;
    }

    if (!drain(frames, error)) {
        return SendResult::Error;
    }
    return SendResult::Ok;
}

// 把解码器当前内部缓存的所有帧都取出来。返回 false 表示真出错。
bool VideoDecoder::drain(std::vector<core::FrameInfo>& frames, std::string& error)
{
    for (;;) {
        const int ret = avcodec_receive_frame(m_codec, m_frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            return true;   // 暂时没有更多帧，正常
        }
        if (ret < 0) {
            error = "avcodec_receive_frame: " + ffmpegErrorText(ret);
            return false;
        }

        core::FrameInfo frame;
        const bool converted = convertToRgba(frame, error);
        av_frame_unref(m_frame);   // 无论成败都要归还帧缓冲
        if (!converted) {
            return false;
        }

        frames.push_back(std::move(frame));
    }
}

bool VideoDecoder::convertToRgba(core::FrameInfo& out, std::string& error)
{
    const int width = m_frame->width > 0 ? m_frame->width : m_codec->width;
    const int height = m_frame->height > 0 ? m_frame->height : m_codec->height;
    if (width <= 0 || height <= 0) {
        error = "解码帧尺寸无效";
        return false;
    }

    // getCached：参数不变时复用已有的转换上下文，避免每帧重新分配
    m_sws = sws_getCachedContext(m_sws,
                                 m_frame->width, m_frame->height,
                                 static_cast<AVPixelFormat>(m_frame->format),
                                 width, height, AV_PIX_FMT_RGBA,
                                 SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!m_sws) {
        error = "sws_getCachedContext 失败";
        return false;
    }

    out.width = width;
    out.height = height;
    out.stride = width * 4;
    out.rgba.resize(static_cast<std::size_t>(out.stride) * height);

    std::uint8_t* destination[4] = {out.rgba.data(), nullptr, nullptr, nullptr};
    const int destinationStride[4] = {out.stride, 0, 0, 0};

    const int written = sws_scale(m_sws, m_frame->data, m_frame->linesize, 0, m_frame->height,
                                  destination, destinationStride);
    // 正常时返回写出的行数，应等于目标高度；不等于说明上下文或参数异常
    if (written != height) {
        error = "sws_scale 输出行数异常: " + std::to_string(written) + " / " + std::to_string(height);
        return false;
    }

    // frame->pts 用的是该流的时间基，乘 time_base 才是时间，统一换算到微秒。
    // 缺失时只置 hasPts=false，不要把无意义的 0 当成真实时间戳。
    out.hasPts = (m_frame->pts != AV_NOPTS_VALUE && m_stream.timeBase.den > 0);
    if (out.hasPts) {
        const AVRational timeBase = {m_stream.timeBase.num, m_stream.timeBase.den};
        out.ptsUs = av_rescale_q(m_frame->pts, timeBase, AV_TIME_BASE_Q);
    }

    return true;
}

}  // namespace player::media
