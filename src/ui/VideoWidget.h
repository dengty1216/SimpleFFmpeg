#pragma once

#include <QImage>
#include <QWidget>

namespace player::ui {

// 只做一件事：把一张 QImage 按等比缩放画出来，不变形。
// 默认完整显示（比例不一致时留黑边）；开启填充模式后铺满控件并居中裁剪。
// 它不认识 FFmpeg，也不做任何解码，只接收上层送来的成品画面。
class VideoWidget : public QWidget {
    Q_OBJECT

public:
    explicit VideoWidget(QWidget* parent = nullptr);

    // 传空 QImage 表示清屏
    void setImage(const QImage& image);
    void clearImage();

    // true: 等比放大到铺满控件并居中裁剪（无黑边，可能裁掉画面边缘）
    // false: 等比缩放完整显示，比例不一致时留黑边
    void setFillWindow(bool fill);
    bool fillWindow() const { return m_fillWindow; }

    // 当前画面的原始尺寸（无画面时为空）
    QSize imageSize() const { return m_image.size(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage m_image;
    bool   m_fillWindow = false;
};

}  // namespace player::ui
