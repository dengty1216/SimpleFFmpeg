#include "ui/MainWindow.h"

#include "app/PlayerController.h"
#include "ui/VideoWidget.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace player::ui {

MainWindow::MainWindow(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("SimpleFFmpeg · S3 多线程播放"));
    resize(960, 600);

    m_controller = new player::app::PlayerController(this);

    m_openButton = new QPushButton(QStringLiteral("打开文件"), this);
    m_playButton = new QPushButton(QStringLiteral("播放"), this);
    m_playButton->setEnabled(false);

    m_infoLabel = new QLabel(QStringLiteral("未打开文件"), this);
    m_infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_statusLabel = new QLabel(QStringLiteral("就绪"), this);
    m_statusLabel->setStyleSheet(QStringLiteral("color: #888888;"));

    m_statsLabel = new QLabel(this);
    m_statsLabel->setStyleSheet(QStringLiteral("color: #888888;"));

    m_fillCheck = new QCheckBox(QStringLiteral("填充窗口（裁剪）"), this);
    m_fillCheck->setToolTip(
        QStringLiteral("窗口比例与视频不一致时，裁剪画面边缘填满窗口"));

    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(m_openButton);
    toolbar->addWidget(m_playButton);
    toolbar->addWidget(m_fillCheck);
    toolbar->addSpacing(12);
    toolbar->addWidget(m_infoLabel, 1);

    m_video = new VideoWidget(this);

    auto* bottom = new QHBoxLayout;
    bottom->addWidget(m_statusLabel);
    bottom->addStretch(1);
    bottom->addWidget(m_statsLabel);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);
    root->addLayout(toolbar);
    root->addWidget(m_video, 1);
    root->addLayout(bottom);

    m_statsTimer = new QTimer(this);
    m_statsTimer->setInterval(200);
    connect(m_statsTimer, &QTimer::timeout, this, &MainWindow::updateStats);
    m_statsTimer->start();

    connect(m_openButton, &QPushButton::clicked, this, &MainWindow::openMediaFile);
    connect(m_playButton, &QPushButton::clicked,
            m_controller, &player::app::PlayerController::togglePlayPause);
    connect(m_fillCheck, &QCheckBox::toggled,
            m_video, &VideoWidget::setFillWindow);
    connect(m_controller, &player::app::PlayerController::frameReady,
            this, [this](const QImage& image) { m_video->setImage(image); });
    connect(m_controller, &player::app::PlayerController::stateChanged,
            this, &MainWindow::updateUiState);
    connect(m_controller, &player::app::PlayerController::errorOccurred,
            this, &MainWindow::showError);
}

void MainWindow::openMediaFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("打开媒体文件"),
        QString(),
        QStringLiteral("媒体文件 (*.mp4 *.mov *.mkv *.ts *.avi);;所有文件 (*.*)"));
    if (path.isEmpty()) {
        return;
    }

    QString errorMessage;
    if (!m_controller->openFile(path, errorMessage)) {
        m_video->clearImage();
        m_infoLabel->setText(QStringLiteral("未打开文件"));
        showError(errorMessage);
        updateUiState();
        return;
    }

    m_currentFile = QFileInfo(path).fileName();
    m_infoLabel->setText(m_controller->mediaSummary());
    setWindowTitle(QStringLiteral("SimpleFFmpeg · S3 · %1").arg(m_currentFile));
    m_statusLabel->setText(QStringLiteral("已打开"));

    m_video->clearImage();
    fitWindowToVideo();
    m_controller->play();
}

void MainWindow::fitWindowToVideo()
{
    const QSize videoSize = m_controller->videoSize();
    if (videoSize.width() <= 0 || videoSize.height() <= 0) {
        return;
    }

    // 最大化/全屏时 resize() 只修改“恢复尺寸”，不会改变当前窗口，
    // 保留用户窗口状态，直接跳过自动对齐
    if (isMaximized() || isFullScreen()) {
        return;
    }

    // 窗口刚构造、尚未显示时布局可能还没计算完，先强制激活，
    // 保证下面的画面区尺寸与 chrome 差值有效
    if (QLayout* rootLayout = layout()) {
        rootLayout->activate();
    }

    // 窗口里除画面区以外的固定占用：工具栏、状态行、边距、布局间距
    const QSize videoArea = m_video->size();
    if (videoArea.width() <= 0 || videoArea.height() <= 0) {
        return;
    }
    const QSize chrome = size() - videoArea;
    // 标题栏与窗口边框不在客户区 size() 内，单独预留
    const QSize frameExtra = frameGeometry().size() - size();

    const int minWidth = std::max(1, m_video->minimumWidth());
    const int minHeight = std::max(1, m_video->minimumHeight());

    // 沿用当前画面区宽度，按视频比例算高度，使画面区与视频比例一致
    int targetWidth = std::max(videoArea.width(), minWidth);
    int targetHeight = static_cast<int>(
        std::lround(static_cast<double>(targetWidth) * videoSize.height() / videoSize.width()));
    if (targetHeight < minHeight) {
        targetHeight = minHeight;
        targetWidth = static_cast<int>(std::lround(
            static_cast<double>(targetHeight) * videoSize.width() / videoSize.height()));
    }

    // 限制在屏幕可用范围内（留 10% 余量），宽高都扣除固定占用与窗口装饰
    if (QScreen* s = screen()) {
        const QRect avail = s->availableGeometry();
        const int maxContentWidth = std::max(
            1, static_cast<int>(avail.width() * 0.9) - chrome.width() - frameExtra.width());
        const int maxContentHeight = std::max(
            1, static_cast<int>(avail.height() * 0.9) - chrome.height() - frameExtra.height());

        if (targetHeight > maxContentHeight) {
            targetHeight = maxContentHeight;
            targetWidth = static_cast<int>(std::lround(
                static_cast<double>(targetHeight) * videoSize.width() / videoSize.height()));
        }
        if (targetWidth > maxContentWidth) {
            targetWidth = maxContentWidth;
            targetHeight = static_cast<int>(std::lround(
                static_cast<double>(targetWidth) * videoSize.height() / videoSize.width()));
        }
        // 极端宽高比下，屏幕上限可能与最小尺寸冲突：保证不低于最小尺寸，
        // 避免 resize() 被布局钳制后画面区比例与视频不一致
        if (targetWidth < minWidth) {
            targetWidth = minWidth;
            targetHeight = static_cast<int>(std::lround(
                static_cast<double>(targetWidth) * videoSize.height() / videoSize.width()));
        }
        if (targetHeight < minHeight) {
            targetHeight = minHeight;
            targetWidth = static_cast<int>(std::lround(
                static_cast<double>(targetHeight) * videoSize.width() / videoSize.height()));
        }
    }

    const QRect oldFrame = frameGeometry();
    resize(targetWidth + chrome.width(), targetHeight + chrome.height());

    // 只改大小会让靠右/靠下的窗口右下角跑出屏幕：
    // 按新尺寸推算外框，把窗口整体夹回可用区域
    if (QScreen* s = screen()) {
        const QRect avail = s->availableGeometry();
        QRect frame = oldFrame;
        frame.setSize(QSize(targetWidth + chrome.width(), targetHeight + chrome.height()) + frameExtra);

        int dx = 0;
        int dy = 0;
        if (frame.right() > avail.right()) {
            dx = avail.right() - frame.right();
        }
        if (frame.left() + dx < avail.left()) {
            dx = avail.left() - frame.left();
        }
        if (frame.bottom() > avail.bottom()) {
            dy = avail.bottom() - frame.bottom();
        }
        if (frame.top() + dy < avail.top()) {
            dy = avail.top() - frame.top();
        }
        if (dx != 0 || dy != 0) {
            move(pos() + QPoint(dx, dy));
        }
    }
}

void MainWindow::updateUiState()
{
    const bool open = m_controller->isOpen();
    const bool finished = m_controller->isFinished();
    const bool failed = m_controller->isFailed();

    m_playButton->setEnabled(open && !finished && !failed);
    m_playButton->setText(m_controller->isPlaying() ? QStringLiteral("暂停")
                                                   : QStringLiteral("播放"));

    if (!open) {
        m_statusLabel->setText(QStringLiteral("就绪"));
    } else if (failed) {
        m_statusLabel->setText(QStringLiteral("播放出错"));
    } else if (finished) {
        m_statusLabel->setText(QStringLiteral("播放结束"));
    } else if (m_controller->isPlaying()) {
        m_statusLabel->setText(QStringLiteral("播放中"));
    } else {
        m_statusLabel->setText(QStringLiteral("已暂停"));
    }
}

void MainWindow::updateStats()
{
    m_statsLabel->setText(m_controller->statsSummary());
}

void MainWindow::showError(const QString& message)
{
    m_statusLabel->setText(QStringLiteral("错误: %1").arg(message));
    QMessageBox::warning(this, QStringLiteral("播放出错"), message);
}

}  // namespace player::ui
