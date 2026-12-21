#pragma once

#include <QString>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QTimer;

namespace player::app {
class PlayerController;
}

namespace player::ui {

class VideoWidget;

// S2 的主窗口：打开文件、播放/暂停、显示画面。
// 只负责界面，播放逻辑全部在 app::PlayerController 里。
class MainWindow : public QWidget {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void setupUi();
    void openMediaFile();
    void fitWindowToVideo();
    void updateUiState();
    void updateStats();
    void showError(const QString& message);

    player::app::PlayerController* m_controller = nullptr;
    VideoWidget*                   m_video = nullptr;
    QPushButton*                   m_openButton = nullptr;
    QPushButton*                   m_playButton = nullptr;
    QCheckBox*                     m_fillCheck = nullptr;
    QLabel*                        m_infoLabel = nullptr;
    QLabel*                        m_statusLabel = nullptr;
    QLabel*                        m_statsLabel = nullptr;
    QTimer*                        m_statsTimer = nullptr;

    QString m_currentFile;
};

}  // namespace player::ui
