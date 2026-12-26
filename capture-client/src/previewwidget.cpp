#include "previewwidget.h"

#include "ui/icons.h"
#include "ui/theme.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>

namespace labbeam {

PreviewWidget::PreviewWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(460, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAutoFillBackground(false);
}

void PreviewWidget::setFrame(const QImage& image)
{
    image_ = image;
    update();
}

void PreviewWidget::clear()
{
    image_ = QImage();
    update();
}

void PreviewWidget::setRunning(bool running)
{
    if (running_ == running) {
        return;
    }
    running_ = running;
    update();
}

QSize PreviewWidget::sizeHint() const
{
    return QSize(800, 450);
}

void PreviewWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF stage(rect());
    if (stage.width() < 4.0 || stage.height() < 4.0) {
        return;
    }

    QPainterPath stagePath;
    stagePath.addRoundedRect(stage, 12.0, 12.0);
    painter.save();
    painter.setClipPath(stagePath);

    QLinearGradient background(stage.topLeft(), stage.bottomRight());
    background.setColorAt(0.0, ui::color::StageTop);
    background.setColorAt(1.0, ui::color::StageBottom);
    painter.fillRect(stage, background);

    // 极淡的点阵让舞台有一点质感，又不至于抢走
    // 采集画面的注意力。
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 11));
    constexpr qreal kDotStep = 26.0;
    for (qreal y = stage.top() + kDotStep * 0.75; y < stage.bottom(); y += kDotStep) {
        for (qreal x = stage.left() + kDotStep * 0.75; x < stage.right(); x += kDotStep) {
            painter.drawEllipse(QPointF(x, y), 0.8, 0.8);
        }
    }

    const QRectF imageArea = stage.adjusted(12.0, 12.0, -12.0, -12.0);
    if (image_.isNull()) {
        // ------------------------------------------------------------ 空态
        const qreal centerX = stage.center().x();
        const qreal centerY = stage.center().y();
        const QRectF circle(centerX - 24.0, centerY - 66.0, 48.0, 48.0);
        painter.setPen(QPen(QColor(255, 255, 255, 30), 1.0));
        painter.setBrush(QColor(255, 255, 255, 16));
        painter.drawEllipse(circle);
        ui::paintIcon(painter, ui::Icon::Play, QColor(203, 213, 225),
                      circle.adjusted(16.0, 15.0, -14.0, -15.0));

        const QFont titleFont = ui::uiFont(14, 600, false);
        painter.setFont(titleFont);
        painter.setPen(QColor(226, 232, 240));
        const QRectF titleRect(stage.left(), centerY - 4.0, stage.width(), 24.0);
        painter.drawText(titleRect, Qt::AlignHCenter | Qt::AlignVCenter,
                         running_ ? QStringLiteral("正在等待首帧…") : QStringLiteral("还没有画面"));

        const QFont hintFont = ui::uiFont(11, 400, false);
        painter.setFont(hintFont);
        painter.setPen(QColor(148, 163, 184));
        const QRectF hintRect(stage.left() + 24.0, centerY + 22.0, stage.width() - 48.0, 22.0);
        painter.drawText(hintRect, Qt::AlignHCenter | Qt::AlignVCenter,
                         running_ ? QStringLiteral("采集线程已启动，首帧到达后会立即显示")
                                  : QStringLiteral("选择采集范围与帧率，点击右侧「开始预览」"));
        painter.restore();
        return;
    }

    // ------------------------------------------------------------- 实时画面
    const QSize scaled = image_.size().scaled(imageArea.size().toSize(), Qt::KeepAspectRatio);
    const QRectF target(imageArea.x() + (imageArea.width() - scaled.width()) / 2.0,
                        imageArea.y() + (imageArea.height() - scaled.height()) / 2.0,
                        scaled.width(),
                        scaled.height());

    QPainterPath clip;
    clip.addRoundedRect(target, 8.0, 8.0);
    painter.setClipPath(clip);
    painter.drawImage(target, image_);
    painter.restore();

    // 画面周围一圈细浅色描边（画在裁剪区之外，
    // 避免描边被裁掉一半）。
    painter.save();
    painter.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(target.adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);
    painter.restore();

    painter.save();
    painter.setPen(QPen(QColor(255, 255, 255, 16), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(stage.adjusted(0.5, 0.5, -0.5, -0.5), 12.0, 12.0);
    painter.restore();
}

} // 命名空间 labbeam
