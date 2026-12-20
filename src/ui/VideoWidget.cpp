#include "ui/VideoWidget.h"

#include <QPainter>
#include <QPaintEvent>

namespace player::ui {

VideoWidget::VideoWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(320, 180);
    // 背景由我们自己填满，允许 Qt 跳过默认清屏，减少一次全窗口填充
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAutoFillBackground(false);
}

void VideoWidget::setImage(const QImage& image)
{
    m_image = image;
    update();
}

void VideoWidget::clearImage()
{
    m_image = QImage();
    update();
}

void VideoWidget::setFillWindow(bool fill)
{
    if (m_fillWindow == fill) {
        return;
    }
    m_fillWindow = fill;
    update();
}

void VideoWidget::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);

    if (m_image.isNull()) {
        painter.setPen(Qt::darkGray);
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("未打开媒体文件"));
        return;
    }

    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    if (m_fillWindow) {
        // 铺满：按"覆盖"缩放，超出控件的部分被裁剪掉，画面仍然不变形
        const QSize targetSize = m_image.size().scaled(size(), Qt::KeepAspectRatioByExpanding);
        const QPoint topLeft((width() - targetSize.width()) / 2,
                             (height() - targetSize.height()) / 2);
        painter.setClipRect(rect());
        painter.drawImage(QRect(topLeft, targetSize), m_image);
        return;
    }

    // 等比缩放 + 居中，避免画面被拉伸变形
    const QSize targetSize = m_image.size().scaled(size(), Qt::KeepAspectRatio);
    const QPoint topLeft((width() - targetSize.width()) / 2,
                         (height() - targetSize.height()) / 2);

    painter.drawImage(QRect(topLeft, targetSize), m_image);
}

}  // namespace player::ui
