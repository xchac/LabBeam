#pragma once

#include <QImage>
#include <QWidget>

namespace labbeam {

// 在深色圆角舞台上绘制最新预览帧（保持宽高比缩放）；没有帧时
// 显示空态提示。它从不负责采集或编码工作；GUI 只把
// LatestFrameSlot 中的最新帧喂给它。
class PreviewWidget : public QWidget {
public:
    explicit PreviewWidget(QWidget* parent = nullptr);

    void setFrame(const QImage& image);
    void clear();
    // 控制空态文案（"还没有画面" 或 "正在等待首帧…"）。
    void setRunning(bool running);
    bool isRunning() const { return running_; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage image_;
    bool running_ = false;
};

} // 命名空间 labbeam
