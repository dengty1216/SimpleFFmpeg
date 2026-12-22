#include "app/PlayerController.h"

#include <QMetaObject>
#include <QTimer>

#include <chrono>
#include <utility>
#include <vector>

namespace player::app {
namespace {

constexpr double kDefaultFrameIntervalMs = 33.3;   // 帧率未知时的兜底（约 30fps）
constexpr std::size_t kPacketQueueCapacity = 64;   // 压缩包队列上限（背压）
constexpr std::size_t kFrameQueueCapacity = 4;     // 帧队列上限（背压，约 133ms @30fps）

using Clock = std::chrono::steady_clock;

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
    , m_packetQueue(kPacketQueueCapacity)
    , m_frameQueue(kFrameQueueCapacity)
    , m_timer(new QTimer(this))
{
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &PlayerController::onTick);
}

PlayerController::~PlayerController()
{
    // 先停 UI 定时器，再通知并 join 工作线程，最后才允许析构 media 对象
    m_timer->stop();
    stopThreads();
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
    m_videoStreamIndex = m_decoder.streamInfo().index;
    m_frameIntervalMs = frameIntervalFrom(m_decoder.streamInfo());
    m_timer->setInterval(static_cast<int>(m_frameIntervalMs + 0.5));

    m_eof = false;
    m_failed = false;
    m_playing = false;

    m_workerAbort.store(false);
    m_workerFailed.store(false);
    m_decodeFinished.store(false);
    {
        std::lock_guard<std::mutex> lock(m_errorMutex);
        m_workerError.clear();
    }
    m_decodedFrameCount.store(0);
    m_decodeCostUsTotal.store(0);
    m_packetQueue.reset();
    m_frameQueue.reset();

    m_demuxThread = std::thread(&PlayerController::demuxLoop, this);
    m_decodeThread = std::thread(&PlayerController::decodeLoop, this);

    emit stateChanged();
    return true;
}

void PlayerController::closeMedia()
{
    m_timer->stop();
    m_playing = false;
    m_eof = false;
    m_failed = false;
    m_videoStreamIndex = -1;
    stopThreads();
    m_decoder.close();
    m_demuxer.close();
    emit stateChanged();
}

void PlayerController::stopThreads()
{
    m_workerAbort.store(true);
    m_packetQueue.abort();
    m_frameQueue.abort();

    if (m_demuxThread.joinable()) {
        m_demuxThread.join();
    }
    if (m_decodeThread.joinable()) {
        m_decodeThread.join();
    }

    m_packetQueue.reset();
    m_frameQueue.reset();
    m_workerAbort.store(false);
}

void PlayerController::recordWorkerError(const std::string& message)
{
    // 先写错误文本再置失败标志：主线程看到标志时文本一定已经可见；只记录第一条错误
    bool firstError = false;
    {
        std::lock_guard<std::mutex> lock(m_errorMutex);
        if (!m_workerFailed.load()) {
            m_workerError = message;
            m_workerFailed.store(true, std::memory_order_release);
            firstError = true;
        }
    }

    if (firstError) {
        // 工作线程不直接碰 UI；投递到 PlayerController 所在的主线程处理。
        // 以 this 作为 context：对象销毁时 Qt 会丢弃尚未执行的 queued 调用。
        QMetaObject::invokeMethod(this, [this] { handleWorkerFailure(); }, Qt::QueuedConnection);
    }
}

void PlayerController::handleWorkerFailure()
{
    // 只在主线程调用：queued 调用和 onTick 可能同时到达，m_failed 保证只处理一次
    if (m_failed) {
        return;
    }
    if (!m_workerFailed.load(std::memory_order_acquire)) {
        return;   // 旧文件残留的 queued 调用：openFile/closeMedia 已重置状态
    }

    QString message;
    {
        std::lock_guard<std::mutex> lock(m_errorMutex);
        message = toQString(m_workerError);
    }
    if (message.isEmpty()) {
        message = QStringLiteral("后台解码线程出错");
    }

    m_timer->stop();
    m_playing = false;
    m_failed = true;
    emit errorOccurred(message);
    emit stateChanged();
}

void PlayerController::demuxLoop()
{
    while (!m_workerAbort.load() && !m_workerFailed.load()) {
        media::Packet packet;
        std::string error;
        const media::ReadResult read = m_demuxer.readPacket(packet, error);

        if (m_workerAbort.load()) {
            return;
        }

        if (read == media::ReadResult::Error) {
            recordWorkerError("读包失败: " + error);
            m_packetQueue.abort();
            m_frameQueue.abort();    // 同时唤醒可能阻塞在 push 的解码线程
            return;
        }
        if (read == media::ReadResult::TryAgain) {
            recordWorkerError("读包暂时无数据（TryAgain，本地文件不应出现）");
            m_packetQueue.abort();
            m_frameQueue.abort();
            return;
        }
        if (read == media::ReadResult::EndOfStream) {
            m_packetQueue.close();   // 生产者结束：解码线程取完剩余包后自行 flush
            return;
        }
        if (packet.streamIndex() != m_videoStreamIndex) {
            continue;   // 音频包在 S3 阶段仍不处理
        }
        const core::PushResult pushResult = m_packetQueue.push(std::move(packet));
        if (pushResult == core::PushResult::Aborted) {
            return;
        }
        if (pushResult == core::PushResult::Closed) {
            // 生产端运行期间包队列不该被 close；显式记录错误，不静默当成 abort
            recordWorkerError("包队列在写包时已关闭");
            m_frameQueue.abort();
            return;
        }
    }
}

void PlayerController::decodeLoop()
{
    std::string error;
    std::vector<core::FrameInfo> produced;

    while (!m_workerAbort.load() && !m_workerFailed.load()) {
        media::Packet packet;
        if (!m_packetQueue.pop(packet)) {
            break;   // EOF（队列 close 后取空）或被 abort
        }
        if (m_workerAbort.load() || m_workerFailed.load()) {
            break;
        }

        produced.clear();
        const auto start = Clock::now();
        const media::SendResult result = m_decoder.pushPacket(packet, produced, error);
        const auto costUs = std::chrono::duration_cast<std::chrono::microseconds>(
                                Clock::now() - start).count();

        if (result == media::SendResult::Error) {
            recordWorkerError("解码失败: " + error);
            m_packetQueue.abort();   // 唤醒可能阻塞在 push 的 demux 线程
            m_frameQueue.abort();
            m_decodeFinished.store(true);
            return;
        }
        if (result == media::SendResult::EndOfStream) {
            break;
        }

        if (!produced.empty()) {
            m_decodeCostUsTotal.fetch_add(static_cast<std::uint64_t>(costUs));
            m_decodedFrameCount.fetch_add(static_cast<std::uint64_t>(produced.size()));
        }

        bool queued = true;
        for (auto& frame : produced) {
            const core::PushResult pushResult = m_frameQueue.push(std::move(frame));
            if (pushResult != core::PushResult::Ok) {
                queued = false;
                if (pushResult == core::PushResult::Closed) {
                    recordWorkerError("帧队列在推帧时已关闭");
                }
                break;
            }
        }
        if (!queued) {
            break;   // 被 abort 唤醒，或队列被意外关闭
        }
    }

    if (m_workerAbort.load() || m_workerFailed.load()) {
        if (m_workerFailed.load()) {
            m_frameQueue.abort();
            m_decodeFinished.store(true);
        }
        return;
    }

    // 文件读完必须 flush 一次，否则解码器里压着的最后几帧会丢
    produced.clear();
    const auto flushStart = Clock::now();
    const media::SendResult flushResult = m_decoder.flush(produced, error);
    const auto flushCostUs = std::chrono::duration_cast<std::chrono::microseconds>(
                                 Clock::now() - flushStart).count();

    if (flushResult == media::SendResult::Error) {
        recordWorkerError("解码 flush 失败: " + error);
        m_frameQueue.abort();
        m_decodeFinished.store(true);
        return;
    }
    if (!produced.empty()) {
        m_decodeCostUsTotal.fetch_add(static_cast<std::uint64_t>(flushCostUs));
        m_decodedFrameCount.fetch_add(static_cast<std::uint64_t>(produced.size()));
    }

    for (auto& frame : produced) {
        const core::PushResult pushResult = m_frameQueue.push(std::move(frame));
        if (pushResult == core::PushResult::Aborted) {
            return;   // 被 abort，不标记完成
        }
        if (pushResult == core::PushResult::Closed) {
            recordWorkerError("帧队列在 flush 推帧时已关闭");
            m_decodeFinished.store(true);
            return;
        }
    }

    m_frameQueue.close();
    m_decodeFinished.store(true);
}

void PlayerController::play()
{
    if (!isOpen() || m_playing || m_eof || m_failed) {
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
    if (m_workerFailed.load(std::memory_order_acquire)) {
        handleWorkerFailure();
        return;
    }

    core::FrameInfo frame;
    if (m_frameQueue.tryPop(frame)) {
        // QImage 借用 FrameInfo 的缓冲，copy 一次脱开 frame 的局部生命周期
        const QImage borrowed(frame.rgba.data(), frame.width, frame.height, frame.stride,
                              QImage::Format_RGBA8888);
        emit frameReady(borrowed.copy());
        return;
    }

    if (m_decodeFinished.load(std::memory_order_acquire) && m_frameQueue.isClosed()) {
        // 后台已经读完并 flush，队列也取空：停在最后一帧上
        m_timer->stop();
        m_playing = false;
        m_eof = true;
        emit stateChanged();
        return;
    }

    // 队列暂时为空：后台线程序列还在解码，保留定时器等下一 tick
}

QString PlayerController::mediaSummary() const
{
    if (!m_decoder.isOpen()) {
        return QStringLiteral("未打开文件");
    }

    const core::StreamInfo& stream = m_decoder.streamInfo();
    const QString duration = m_info.hasDuration
        ? QStringLiteral("%1 s").arg(m_info.durationUs / 1000000.0, 0, 'f', 2)
        : QStringLiteral("时长未知");
    return QStringLiteral("%1  %2x%3  %4 fps  %5")
        .arg(toQString(stream.codecName))
        .arg(stream.width)
        .arg(stream.height)
        .arg(stream.frameRate.toDouble(), 0, 'f', 3)
        .arg(duration);
}

QString PlayerController::statsSummary() const
{
    const qulonglong packetQueued = static_cast<qulonglong>(m_packetQueue.size());
    const qulonglong packetCapacity = static_cast<qulonglong>(m_packetQueue.capacity());
    const qulonglong frameQueued = static_cast<qulonglong>(m_frameQueue.size());
    const qulonglong frameCapacity = static_cast<qulonglong>(m_frameQueue.capacity());
    const qulonglong frames = static_cast<qulonglong>(m_decodedFrameCount.load());
    const qulonglong costUs = static_cast<qulonglong>(m_decodeCostUsTotal.load());
    const double avgMs = frames > 0
        ? (static_cast<double>(costUs) / 1000.0) / static_cast<double>(frames)
        : 0.0;

    return QStringLiteral("包队列 %1/%2  帧队列 %3/%4  解码 %5 ms/帧  已解 %6 帧  丢帧 0")
        .arg(packetQueued).arg(packetCapacity)
        .arg(frameQueued).arg(frameCapacity)
        .arg(avgMs, 0, 'f', 2)
        .arg(frames);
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
