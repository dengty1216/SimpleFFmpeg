#pragma once

#include "core/MediaTypes.h"
#include "media/Demuxer.h"
#include "media/Packet.h"
#include "media/VideoDecoder.h"

#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>

#include <deque>
#include <string>

class QTimer;

namespace player::app {

// S2 的播放驱动：单线程、定时器取帧。
//
// 职责边界：
//   · 只产出 QImage，不碰任何 ui 控件；
//   · 内部使用 S1 的 Demuxer + VideoDecoder，不出现 FFmpeg 类型；
//   · 时间节奏由 QTimer 近似，S4 再用音频时钟校准。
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

    // 供界面显示的一行摘要（编码、分辨率、帧率、时长）
    QString mediaSummary() const;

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
    // 读包直到攒出至少一帧，或到达文件末尾。返回 false 表示真出错。
    bool fillFrameQueue(QString& errorMessage);

    media::Demuxer      m_demuxer;
    media::VideoDecoder m_decoder;
    media::Packet       m_packet;
    core::MediaInfo     m_info;

    QTimer*                     m_timer = nullptr;
    std::deque<core::FrameInfo> m_pendingFrames;

    double m_frameIntervalMs = 33.3;
    bool   m_playing = false;
    bool   m_eof = false;
    bool   m_flushed = false;   // flush 只能做一次
};

}  // namespace player::app
