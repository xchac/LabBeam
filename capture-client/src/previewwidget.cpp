#include "previewwidget.h"

#include <QPainter>
#include <QPaintEvent>
#include <QFontMetrics>

namespace labbeam {

PreviewWidget::PreviewWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(640, 340);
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

QSize PreviewWidget::sizeHint() const
{
    return QSize(1000, 560);
}

void PreviewWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), QColor(11, 15, 20));

    const QRect content = rect().adjusted(12, 12, -12, -12);
    if (content.width() <= 0 || content.height() <= 0) {
        return;
    }

    painter.setPen(QPen(QColor(45, 55, 70), 1));
    painter.setBrush(QColor(8, 11, 16));
    painter.drawRoundedRect(content, 8, 8);

    if (image_.isNull()) {
        painter.setPen(QColor(148, 163, 184));
        QFont placeholderFont = font();
        placeholderFont.setPointSize(12);
        painter.setFont(placeholderFont);
        painter.drawText(content, Qt::AlignCenter,
                         QStringLiteral("等待屏幕画面…\n点击“开始预览”开始采集（默认启动后会自动开始）"));
        return;
    }

    const QSize scaled = image_.size().scaled(content.size(), Qt::KeepAspectRatio);
    const QRect target(QPoint(content.x() + (content.width() - scaled.width()) / 2,
                              content.y() + (content.height() - scaled.height()) / 2),
                       scaled);

    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(target, image_);

    painter.setPen(QPen(QColor(80, 96, 120), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(target.adjusted(0, 0, -1, -1));

    // Small source-resolution tag in the corner; actual frame size comes from
    // the capture thread, which is useful when testing a selected region.
    const QString tag = QStringLiteral("%1 × %2").arg(image_.width()).arg(image_.height());
    QFont tagFont = font();
    tagFont.setPointSize(9);
    painter.setFont(tagFont);
    const QFontMetrics metrics(tagFont);
    const QSize textSize = metrics.size(Qt::TextSingleLine, tag);
    const QRect tagRect(target.right() - textSize.width() - 18, target.bottom() - textSize.height() - 12,
                        textSize.width() + 12, textSize.height() + 6);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 150));
    painter.drawRoundedRect(tagRect, 4, 4);
    painter.setPen(QColor(226, 232, 240));
    painter.drawText(tagRect, Qt::AlignCenter, tag);
}

} // namespace labbeam
