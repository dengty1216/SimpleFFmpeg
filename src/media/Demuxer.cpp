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

// 把某个流自己的时间基换算成微秒
std::int64_t toMicroseconds(std::int64_t value, AVRational timeBase)
{
    if (timeBase.num <= 0 || timeBase.den <= 0) {
        return 0;
    }
    return av_rescale_q(value, timeBase, AV_TIME_BASE_Q);
}

// 封面图（attached_pic）在容器里也是 video stream，但不是可播放的视频流
bool isAttachedPicture(const AVStream* stream)
{
    return stream != nullptr && (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0;
}

// 选最好的视频流，但跳过 attached_pic
int findBestVideoStream(AVFormatContext* format)
{
    if (!format) {
        return -1;
    }

    const int candidate = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (candidate >= 0
        && static_cast<unsigned int>(candidate) < format->nb_streams
        && !isAttachedPicture(format->streams[candidate])) {
        return candidate;
    }

    for (unsigned int i = 0; i < format->nb_streams; ++i) {
        AVStream* stream = format->streams[i];
        if (stream && stream->codecpar
            && stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO
            && !isAttachedPicture(stream)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

}  // namespace

Demuxer::Demuxer() = default;

Demuxer::~Demuxer()
{
    close();
}

bool Demuxer::open(const std::string& path, std::string& error)
{
    close();

    // 提前验证 AVPacket 能否分配成功，避免读到第一个包才发现内存不足
    Packet probe;
    if (!probe.isValid()) {
        error = "Packet 分配失败：av_packet_alloc 返回空（可能内存不足）";
        return false;
    }

    AVFormatContext* format = nullptr;
    int ret = avformat_open_input(&format, path.c_str(), nullptr, nullptr);
    if (ret < 0) {
        error = "avformat_open_input: " + ffmpegErrorText(ret);
        return false;
    }
    m_format = format;

    // 不调用它就拿不到可靠的分辨率、帧率、时长
    ret = avformat_find_stream_info(m_format, nullptr);
    if (ret < 0) {
        error = "avformat_find_stream_info: " + ffmpegErrorText(ret);
        close();
        return false;
    }

    buildMediaInfo(path);
    return true;
}

void Demuxer::close()
{
    if (m_format) {
        avformat_close_input(&m_format);   // 内部会把指针置空
    }
    m_info = {};
}

ReadResult Demuxer::readPacket(Packet& packet, std::string& error)
{
    error.clear();

    if (!m_format) {
        error = "demuxer 尚未打开";
        return ReadResult::Error;
    }
    if (!packet.isValid()) {
        error = "Packet 无效：内部 AVPacket 未分配（可能内存不足）";
        return ReadResult::Error;
    }

    // av_read_frame 要求目标包处于未引用状态，否则旧缓冲会泄漏
    packet.reset();

    const int ret = av_read_frame(m_format, packet.native());
    if (ret == AVERROR_EOF) {
        return ReadResult::EndOfStream;
    }
    if (ret == AVERROR(EAGAIN)) {
        // 本地文件一般不会出现；单独区分，避免上层误判为播放结束
        return ReadResult::TryAgain;
    }
    if (ret < 0) {
        error = "av_read_frame: " + ffmpegErrorText(ret);
        return ReadResult::Error;
    }
    return ReadResult::Ok;
}

void Demuxer::buildMediaInfo(const std::string& path)
{
    m_info = {};
    m_info.path = path;

    if (m_format->iformat) {
        m_info.formatName = m_format->iformat->name ? m_format->iformat->name : "";
        m_info.formatLongName = m_format->iformat->long_name ? m_format->iformat->long_name : "";
    }

    // format->duration 的单位就是 AV_TIME_BASE（微秒），缺失时统一归 0 并用 hasDuration 标记
    m_info.durationUs = 0;
    m_info.hasDuration = false;
    if (m_format->duration != AV_NOPTS_VALUE && m_format->duration > 0) {
        m_info.durationUs = m_format->duration;
        m_info.hasDuration = true;
    }
    m_info.bitRate = m_format->bit_rate;

    // 让 FFmpeg 帮我们挑最合适的音视频流，比"取第一个"可靠；视频流跳过 attached_pic
    const int videoIndex = findBestVideoStream(m_format);
    const int audioIndex = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    m_info.videoStreamIndex = (videoIndex >= 0) ? videoIndex : -1;
    m_info.audioStreamIndex = (audioIndex >= 0) ? audioIndex : -1;

    for (unsigned int i = 0; i < m_format->nb_streams; ++i) {
        AVStream* stream = m_format->streams[i];
        const AVCodecParameters* parameters = stream->codecpar;
        const bool attachedPic = isAttachedPicture(stream);

        core::StreamInfo info;
        info.index = static_cast<int>(i);
        info.isVideo = (parameters->codec_type == AVMEDIA_TYPE_VIDEO) && !attachedPic;
        info.isAudio = (parameters->codec_type == AVMEDIA_TYPE_AUDIO);

        info.codecName = avcodec_get_name(parameters->codec_id);
        if (const AVCodecDescriptor* descriptor = avcodec_descriptor_get(parameters->codec_id)) {
            info.codecLongName = descriptor->long_name ? descriptor->long_name : "";
        }

        if (info.isVideo) {
            info.width = parameters->width;
            info.height = parameters->height;
            const char* pixFormat = av_get_pix_fmt_name(static_cast<AVPixelFormat>(parameters->format));
            info.pixelFormat = pixFormat ? pixFormat : "";

            // 容器里的 r_frame_rate 常常不可靠，用 av_guess_frame_rate 更稳
            const AVRational rate = av_guess_frame_rate(m_format, stream, nullptr);
            info.frameRate = {rate.num, rate.den};
        }

        info.timeBase = {stream->time_base.num, stream->time_base.den};
        info.durationUs = 0;
        info.hasDuration = false;
        if (stream->duration != AV_NOPTS_VALUE && stream->duration > 0) {
            info.durationUs = toMicroseconds(stream->duration, stream->time_base);
            info.hasDuration = info.durationUs > 0;
        }

        m_info.streams.push_back(std::move(info));
    }
}

}  // namespace player::media
