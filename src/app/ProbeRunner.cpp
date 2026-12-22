#include "app/ProbeRunner.h"

#include "core/MediaTypes.h"
#include "media/Demuxer.h"
#include "media/Packet.h"
#include "media/VideoDecoder.h"

#include <QDir>
#include <QImage>
#include <QString>

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace player::app {
namespace {

using Clock = std::chrono::steady_clock;

double elapsedMs(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::string durationText(bool hasDuration, std::int64_t durationUs)
{
    if (!hasDuration) {
        return "unknown";
    }
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%.3f s", durationUs / 1000000.0);
    return buffer;
}

void printMediaInfo(const core::MediaInfo& info)
{
    std::printf("[probe] path      : %s\n", info.path.c_str());
    std::printf("[probe] format    : %s (%s)\n",
                info.formatName.c_str(), info.formatLongName.c_str());
    std::printf("[probe] duration  : %s\n",
                durationText(info.hasDuration, info.durationUs).c_str());
    std::printf("[probe] bitrate   : %.2f Mbps\n", info.bitRate / 1000000.0);
    std::printf("[probe] streams   : %zu\n", info.streams.size());

    for (const auto& stream : info.streams) {
        const std::string duration = durationText(stream.hasDuration, stream.durationUs);
        if (stream.isVideo) {
            std::printf("  #%d video  %-8s %-24s %dx%d %.3f fps %-10s tb=%d/%d %s\n",
                        stream.index, stream.codecName.c_str(), stream.codecLongName.c_str(),
                        stream.width, stream.height, stream.frameRate.toDouble(),
                        stream.pixelFormat.c_str(), stream.timeBase.num, stream.timeBase.den,
                        duration.c_str());
        } else if (stream.isAudio) {
            std::printf("  #%d audio  %-8s %-24s tb=%d/%d %s\n",
                        stream.index, stream.codecName.c_str(), stream.codecLongName.c_str(),
                        stream.timeBase.num, stream.timeBase.den,
                        duration.c_str());
        } else {
            std::printf("  #%d other  %-8s\n", stream.index, stream.codecName.c_str());
        }
    }

    std::printf("[probe] best video: #%d   best audio: #%d\n",
                info.videoStreamIndex, info.audioStreamIndex);
}

}  // namespace

int runProbe(const ProbeOptions& options)
{
    if (options.inputPath.empty()) {
        std::printf("[probe] 缺少输入文件\n");
        return 2;
    }

    media::Demuxer demuxer;
    std::string error;
    if (!demuxer.open(options.inputPath, error)) {
        std::printf("[probe] 打开失败: %s\n", error.c_str());
        return 1;
    }
    printMediaInfo(demuxer.info());

    media::VideoDecoder decoder;
    if (!decoder.open(demuxer, error)) {
        std::printf("[probe] 解码器打开失败: %s\n", error.c_str());
        return 1;
    }

    const int videoIndex = decoder.streamInfo().index;
    std::printf("\n[probe] decoding stream #%d ...\n", videoIndex);

    QDir().mkpath(QString::fromStdString(options.outputDir));

    media::Packet packet;
    std::vector<core::FrameInfo> frames;

    long long frameCount = 0;
    long long savedCount = 0;
    long long firstPtsUs = 0;
    long long lastPtsUs = 0;
    long long missingPtsCount = 0;
    bool      hasPts = false;      // 用独立布尔量判断"是否见过 PTS"，不能用 -1 当哨兵
    double    totalDecodeMs = 0.0;
    bool      failed = false;

    // 处理一轮产出的帧：统计 + 前 N 帧落盘
    const auto handleFrames = [&](double costMs) {
        for (const auto& frame : frames) {
            if (frame.hasPts) {
                if (!hasPts) {
                    firstPtsUs = frame.ptsUs;
                    hasPts = true;
                }
                lastPtsUs = frame.ptsUs;
            } else {
                ++missingPtsCount;
            }
            ++frameCount;

            if (savedCount < options.saveFrameCount) {
                // FrameInfo 里的 RGBA 缓冲直接交给 QImage，不复制、不转换
                QImage image(frame.rgba.data(), frame.width, frame.height, frame.stride,
                             QImage::Format_RGBA8888);
                const QString name =
                    QStringLiteral("frame_%1.png").arg(static_cast<int>(savedCount), 4, 10, QLatin1Char('0'));
                const QString path =
                    QDir(QString::fromStdString(options.outputDir)).filePath(name);
                if (image.save(path)) {
                    ++savedCount;
                } else {
                    std::printf("[probe] 保存失败: %s\n", path.toUtf8().constData());
                }
            }
        }
        if (!frames.empty()) {
            totalDecodeMs += costMs;
        }
        frames.clear();
    };

    while (!failed) {
        if (options.frameLimit > 0 && frameCount >= options.frameLimit) {
            break;
        }

        const media::ReadResult read = demuxer.readPacket(packet, error);
        if (read == media::ReadResult::Error) {
            std::printf("[probe] 读包出错: %s\n", error.c_str());
            failed = true;
            break;
        }
        if (read == media::ReadResult::TryAgain) {
            // 本地文件同步读取不应出现；出现时不能当 EOF，也不忙等
            std::printf("[probe] 读包暂时无数据（TryAgain，本地文件不应出现）\n");
            failed = true;
            break;
        }
        if (read == media::ReadResult::EndOfStream) {
            break;   // 文件结束
        }
        if (packet.streamIndex() != videoIndex) {
            continue;   // 音频包这一阶段先丢弃
        }

        const auto start = Clock::now();
        const media::SendResult result = decoder.pushPacket(packet, frames, error);
        const double costMs = elapsedMs(start);

        if (result == media::SendResult::Error) {
            std::printf("[probe] 解码出错: %s\n", error.c_str());
            failed = true;
            break;
        }
        handleFrames(costMs);
    }

    // 文件读完必须冲刷一次，否则解码器里缓存的最后几帧会丢
    if (!failed) {
        frames.clear();
        const auto start = Clock::now();
        const media::SendResult result = decoder.flush(frames, error);
        const double costMs = elapsedMs(start);
        if (result == media::SendResult::Error) {
            std::printf("[probe] flush 出错: %s\n", error.c_str());
            failed = true;
        } else {
            handleFrames(costMs);
        }
    }

    std::printf("\n[probe] ---------- summary ----------\n");
    std::printf("[probe] frames      : %lld\n", frameCount);
    std::printf("[probe] png saved   : %lld -> %s\n", savedCount, options.outputDir.c_str());
    if (hasPts) {
        std::printf("[probe] first pts   : %.3f ms\n", firstPtsUs / 1000.0);
        std::printf("[probe] last pts    : %.3f ms\n", lastPtsUs / 1000.0);
        std::printf("[probe] pts span    : %.3f ms\n", (lastPtsUs - firstPtsUs) / 1000.0);
    } else if (frameCount > 0) {
        std::printf("[probe] pts         : 所有帧都缺失 PTS，无法统计时间跨度\n");
    }
    if (missingPtsCount > 0) {
        std::printf("[probe] 缺失 PTS 的帧: %lld\n", missingPtsCount);
    }
    if (frameCount > 0) {
        std::printf("[probe] avg decode  : %.3f ms/frame (含 sws 转换)\n",
                    totalDecodeMs / static_cast<double>(frameCount));
    }
    std::printf("[probe] result      : %s\n", failed ? "FAILED" : "OK");
    return failed ? 1 : 0;
}

}  // namespace player::app
