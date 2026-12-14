#pragma once

#include <QWidget>

class QLabel;
class QPlainTextEdit;

namespace player::ui {

// 阶段 S0 的主窗口：只负责证明 Qt 与 FFmpeg 能在同一进程共存，
// 并把运行库版本、编译配置显示出来，作为后续阶段的排错基线。
class MainWindow : public QWidget {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void setupUi();
    void fillRuntimeInfo();

    QLabel*         m_versionLabel = nullptr;
    QPlainTextEdit* m_configView = nullptr;
};

}  // namespace player::ui
