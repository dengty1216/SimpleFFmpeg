#include "app/PlayerController.h"

#include <QTimer>

#include <utility>
#include <vector>

namespace player::app {
namespace {

constexpr double kDefaultFrameIntervalMs = 33.3;   // 帧率未知时的兜底（约 30fps）

// 帧率可能是 {0,0} 或 {0,1}，直接除会得到 inf/NaN，必须做区间钳制
double frameIntervalFrom(const core::StreamInfo& stream)
{
    const double fps = stream.frameRate.toDouble();
    if (fps <= 0.0) {
        return kDefaultFrameIntervalMs;
    }
    double interval = 1000.0 / fps;
    if (interval < 1.0) {
        interval = 1.0;      // 高于 1000fps 视为异常
    }
    if (interval > 200.0) {
        interval = 200.0;    // 低于 5fps 视为异常
    }
    return interval;
}

QString toQString(const std::string& text)
{
    return QString::fromStdString(text);
}

}  // namespace

PlayerController::PlayerController(QObject* parent)
    : QObject(parent)
    , m_timer(new QTimer(this))
{
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &PlayerController::onTick);
}

PlayerController::~PlayerController()
{
    // 先停掉定时器，避免析构过程中回调再次进入
    m_timer->stop();
    m_pendingFrames.clear();
    m_decoder.close();
    m_demuxer.close();
}

bool PlayerController::openFile(const QString& path, QString& errorMessage)
{
    closeMedia();

    std::string error;
    if (!m_demuxer.open(path.toStdString(), error)) {
        errorMessage = toQString(error);
        return false;
    }

    if (!m_decoder.open(m_demuxer, error)) {
        errorMessage = toQString(error);
        m_demuxer.close();     // 打开解码器失败要回滚，避免留下半开状态
        return false;
    }

    m_info = m_demuxer.info();
    m_frameIntervalMs = frameIntervalFrom(m_decoder.streamInfo());
    m_timer->setInterval(static_cast<int>(m_frameIntervalMs + 0.5));
    m_eof = false;
    m_flushed = false;
    m_playing = false;
    m_pendingFrames.clear();

    emit stateChanged();
    return true;
}

void PlayerController::closeMedia()
{
    m_timer->stop();
    m_playing = false;
    m_eof = false;
    m_flushed = false;
    m_pendingFrames.clear();
    m_decoder.close();
    m_demuxer.close();
    emit stateChanged();
}

void PlayerController::play()
{
    if (!isOpen() || m_playing || m_eof) {
        return;
    }
    m_playing = true;
    m_timer->start();
    emit stateChanged();
}

void PlayerController::pause()
{
    if (!m_playing) {
        return;
    }
    m_timer->stop();
    m_playing = false;
    emit stateChanged();
}

void PlayerController::togglePlayPause()
{
    if (m_playing) {
        pause();
    } else {
        play();
    }
}

void PlayerController::onTick()
{
    if (m_pendingFrames.empty()) {
        QString errorMessage;
        if (!fillFrameQueue(errorMessage)) {
            m_timer->stop();
            m_playing = false;
            emit errorOccurred(errorMessage);
            emit stateChanged();
            return;
        }
    }

    if (m_pendingFrames.empty()) {
        // 读完了，也没有残留帧：停在最后一帧上
        m_timer->stop();
        m_playing = false;
        m_eof = true;
        emit stateChanged();
        return;
    }

    core::FrameInfo frame = std::move(m_pendingFrames.front());
    m_pendingFrames.pop_front();

    // QImage 借用 FrameInfo 的缓冲，必须 copy 才能脱开它的生命周期。
    // 代价是每帧一次 memcpy；S3 会改成跨线程传共享缓冲，这里先保证正确。
    const QImage borrowed(frame.rgba.data(), frame.width, frame.height, frame.stride,
                          QImage::Format_RGBA8888);
    emit frameReady(borrowed.copy());
}

bool PlayerController::fillFrameQueue(QString& errorMessage)
{
    std::string error;
    std::vector<core::FrameInfo> produced;
    const int videoIndex = m_decoder.streamInfo().index;

    while (m_pendingFrames.empty()) {
        const media::ReadResult read = m_demuxer.readPacket(m_packet, error);

        if (read == media::ReadResult::Error) {
            errorMessage = toQString(error);
            return false;
        }

        if (read == media::ReadResult::TryAgain) {
            // 本地文件同步读取不应出现；不能让外层误判为文件结束，也不能忙等
            errorMessage = QStringLiteral("读包暂时无数据（TryAgain，本地文件不应出现）");
            return false;
        }

        if (read == media::ReadResult::EndOfStream) {
            // 文件读完：必须 flush 一次，否则解码器里压着的最后几帧会丢
            if (!m_flushed) {
                m_flushed = true;
                produced.clear();
                const media::SendResult result = m_decoder.flush(produced, error);
                if (result == media::SendResult::Error) {
                    errorMessage = toQString(error);
                    return false;
                }
                for (auto& frame : produced) {
                    m_pendingFrames.push_back(std::move(frame));
                }
            }
            return true;   // 可能为空，由调用方判定"播放结束"
        }

        if (m_packet.streamIndex() != videoIndex) {
            continue;      // 音频包在 S2 阶段仍不处理
        }

        produced.clear();
        const media::SendResult result = m_decoder.pushPacket(m_packet, produced, error);
        if (result == media::SendResult::Error) {
            errorMessage = toQString(error);
            return false;
        }
        for (auto& frame : produced) {
            m_pendingFrames.push_back(std::move(frame));
        }
    }

    return true;
}

QString PlayerController::mediaSummary() const
{
    if (!m_decoder.isOpen()) {
        return QStringLiteral("未打开文件");
    }

    const core::StreamInfo& stream = m_decoder.streamInfo();
    return QStringLiteral("%1  %2x%3  %4 fps  %5 s")
        .arg(toQString(stream.codecName))
        .arg(stream.width)
        .arg(stream.height)
        .arg(stream.frameRate.toDouble(), 0, 'f', 3)
        .arg(m_info.durationUs / 1000000.0, 0, 'f', 2);
}

QSize PlayerController::videoSize() const
{
    if (!m_decoder.isOpen()) {
        return QSize();
    }
    const core::StreamInfo& stream = m_decoder.streamInfo();
    return QSize(stream.width, stream.height);
}

}  // namespace player::app
