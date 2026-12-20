#include "ui/MainWindow.h"

#include "app/PlayerController.h"
#include "ui/VideoWidget.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <cmath>

namespace player::ui {

MainWindow::MainWindow(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("SimpleFFmpeg · S2 单线程播放"));
    resize(960, 600);

    m_controller = new player::app::PlayerController(this);

    m_openButton = new QPushButton(QStringLiteral("打开文件"), this);
    m_playButton = new QPushButton(QStringLiteral("播放"), this);
    m_playButton->setEnabled(false);

    m_infoLabel = new QLabel(QStringLiteral("未打开文件"), this);
    m_infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_statusLabel = new QLabel(QStringLiteral("就绪"), this);
    m_statusLabel->setStyleSheet(QStringLiteral("color: #888888;"));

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

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);
    root->addLayout(toolbar);
    root->addWidget(m_video, 1);
    root->addWidget(m_statusLabel);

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
    setWindowTitle(QStringLiteral("SimpleFFmpeg · S2 · %1").arg(m_currentFile));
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

    // 窗口里除画面区以外的固定占用：工具栏、状态行、边距
    const QSize chrome = size() - m_video->size();
    const QSize currentVideo = m_video->size();
    if (currentVideo.width() <= 0 || currentVideo.height() <= 0) {
        return;
    }

    // 沿用当前画面区宽度，按视频比例算高度，使画面区与视频比例一致
    int targetWidth = currentVideo.width();
    int targetHeight = static_cast<int>(
        std::lround(static_cast<double>(targetWidth) * videoSize.height() / videoSize.width()));

    // 限制在屏幕可用范围内（留 10% 余量），避免超高/超宽视频把窗口撑出屏幕
    if (QScreen* s = screen()) {
        const QRect avail = s->availableGeometry();
        const int maxWidth = static_cast<int>(avail.width() * 0.9);
        const int maxHeight = static_cast<int>(avail.height() * 0.9) - chrome.height();

        if (maxHeight > 0 && targetHeight > maxHeight) {
            targetHeight = maxHeight;
            targetWidth = static_cast<int>(std::lround(
                static_cast<double>(targetHeight) * videoSize.width() / videoSize.height()));
        }
        if (targetWidth > maxWidth) {
            targetWidth = maxWidth;
            targetHeight = static_cast<int>(std::lround(
                static_cast<double>(targetWidth) * videoSize.height() / videoSize.width()));
        }
    }

    resize(targetWidth + chrome.width(), targetHeight + chrome.height());
}

void MainWindow::updateUiState()
{
    const bool open = m_controller->isOpen();
    const bool finished = m_controller->isFinished();

    m_playButton->setEnabled(open && !finished);
    m_playButton->setText(m_controller->isPlaying() ? QStringLiteral("暂停")
                                                   : QStringLiteral("播放"));

    if (!open) {
        m_statusLabel->setText(QStringLiteral("就绪"));
    } else if (finished) {
        m_statusLabel->setText(QStringLiteral("播放结束"));
    } else if (m_controller->isPlaying()) {
        m_statusLabel->setText(QStringLiteral("播放中"));
    } else {
        m_statusLabel->setText(QStringLiteral("已暂停"));
    }
}

void MainWindow::showError(const QString& message)
{
    m_statusLabel->setText(QStringLiteral("错误: %1").arg(message));
    QMessageBox::warning(this, QStringLiteral("播放出错"), message);
}

}  // namespace player::ui
