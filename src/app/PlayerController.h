#pragma once

#include "core/BoundedQueue.h"
#include "core/MediaTypes.h"
#include "media/Demuxer.h"
#include "media/Packet.h"
#include "media/VideoDecoder.h"

#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

class QTimer;

namespace player::app {

// S3 的播放驱动：Demux 线程 + Video 解码线程 + 有界阻塞队列。
//
// 线程模型：
//   Demux 线程   ：读包 → 过滤视频 → PacketQueue（有界，满则阻塞）
//   Video 解码线程：PacketQueue → 解码 + sws 转换 → FrameQueue（有界，满则阻塞）
//   主线程       ：QTimer 每帧从 FrameQueue 非阻塞取一帧，emit frameReady 给界面
//
// 职责边界：
//   · 只产出 QImage，不碰任何 ui 控件；
//   · 内部使用 media 层的 Demuxer / VideoDecoder，不出现 FFmpeg 类型；
//   · 时间节奏仍由 QTimer 近似，S4 再换成音频主时钟。
class PlayerController : public QObject {
    Q_OBJECT

public:
    explicit PlayerController(QObject* parent = nullptr);
    ~PlayerController() override;

    bool openFile(const QString& path, QString& errorMessage);
    void closeMedia();

    bool isOpen() const { return m_decoder.isOpen(); }
    bool isPlaying() const { return m_playing; }
    bool isFinished() const { return m_eof; }
    bool isFailed() const { return m_failed; }

    // 供界面显示的一行摘要（编码、分辨率、帧率、时长）
    QString mediaSummary() const;

    // 供状态栏显示的队列水位 / 解码耗时 / 已解帧数
    QString statsSummary() const;

    // 视频原始尺寸，用于窗口按视频比例对齐；未打开时返回空 QSize
    QSize videoSize() const;

    void play();
    void pause();
    void togglePlayPause();

signals:
    void frameReady(const QImage& image);
    void stateChanged();
    void errorOccurred(const QString& message);

private:
    void onTick();
    void demuxLoop();
    void decodeLoop();
    void stopThreads();
    void recordWorkerError(const std::string& message);
    void handleWorkerFailure();

    media::Demuxer      m_demuxer;
    media::VideoDecoder m_decoder;
    core::MediaInfo     m_info;

    core::BoundedQueue<media::Packet>   m_packetQueue;
    core::BoundedQueue<core::FrameInfo> m_frameQueue;

    QTimer* m_timer = nullptr;

    std::thread              m_demuxThread;
    std::thread              m_decodeThread;
    std::atomic<bool>        m_workerAbort{false};
    std::atomic<bool>        m_workerFailed{false};
    std::atomic<bool>        m_decodeFinished{false};
    std::mutex               m_errorMutex;
    std::string              m_workerError;
    std::atomic<std::uint64_t> m_decodedFrameCount{0};
    std::atomic<std::uint64_t> m_decodeCostUsTotal{0};

    int    m_videoStreamIndex = -1;
    double m_frameIntervalMs = 33.3;
    bool   m_playing = false;
    bool   m_eof = false;
    bool   m_failed = false;
};

}  // namespace player::app
