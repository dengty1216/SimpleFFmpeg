#include "ui/MainWindow.h"

#include "media/FfmpegRuntime.h"

#include <QFont>
#include <QLabel>
#include <QPlainTextEdit>
#include <QVBoxLayout>

namespace player::ui {
namespace {

QString toQString(const std::string& text)
{
    return QString::fromStdString(text);
}

QFont monospaceFont()
{
    QFont font(QStringLiteral("Consolas"));
    font.setStyleHint(QFont::Monospace);
    return font;
}

}  // namespace

MainWindow::MainWindow(QWidget* parent)
    : QWidget(parent)
{
    setupUi();
    fillRuntimeInfo();
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("SimpleFFmpeg · 阶段 S0：环境验证"));
    resize(760, 480);

    auto* title = new QLabel(QStringLiteral("Qt 与 FFmpeg 同进程共存验证"), this);
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto* hint = new QLabel(
        QStringLiteral("以下版本号由 libavutil / libavcodec / libavformat / libswscale / "
                       "libswresample 在运行时返回，能显示出来就说明 DLL 加载成功。"),
        this);
    hint->setWordWrap(true);

    m_versionLabel = new QLabel(this);
    m_versionLabel->setFont(monospaceFont());
    m_versionLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto* configTitle = new QLabel(QStringLiteral("avcodec_configuration()"), this);

    m_configView = new QPlainTextEdit(this);
    m_configView->setReadOnly(true);
    m_configView->setFont(monospaceFont());
    m_configView->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_configView->setMaximumHeight(180);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);
    layout->addWidget(title);
    layout->addWidget(hint);
    layout->addWidget(m_versionLabel);
    layout->addWidget(configTitle);
    layout->addWidget(m_configView);
    layout->addStretch(1);
}

void MainWindow::fillRuntimeInfo()
{
#ifdef _MSC_VER
    const QString compiler = QStringLiteral("MSVC %1").arg(_MSC_VER);
#else
    const QString compiler = QStringLiteral("未知编译器");
#endif

    QString lines = QStringLiteral("Qt %1   ·   %2\n\n")
                        .arg(QString::fromLatin1(qVersion()), compiler);

    for (const auto& library : media::FfmpegRuntime::libraries()) {
        lines += QStringLiteral("%1  %2\n")
                     .arg(toQString(library.name), -14)
                     .arg(toQString(library.versionText));
    }

    m_versionLabel->setText(lines);
    m_configView->setPlainText(toQString(media::FfmpegRuntime::configuration()));
}

}  // namespace player::ui
