#include "levelmeter.h"

#include "theme.h"

#include <QPainter>
#include <QPaintEvent>

#include <algorithm>
#include <cmath>

namespace labbeam::ui {
namespace {
constexpr int kSegments = 6;
} // 匿名命名空间

LevelMeter::LevelMeter(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFixedSize(44, 16);
}

void LevelMeter::setLevel(double fraction)
{
    const double clamped = std::clamp(fraction, 0.0, 1.0);
    if (std::abs(clamped - level_) < 0.005) {
        return;
    }
    level_ = clamped;
    update();
}

QSize LevelMeter::sizeHint() const
{
    return QSize(44, 16);
}

QSize LevelMeter::minimumSizeHint() const
{
    return QSize(44, 16);
}

void LevelMeter::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    int active = 0;
    if (level_ > 0.02) {
        active = std::clamp(static_cast<int>(std::ceil(level_ * kSegments - 0.3)), 0, kSegments);
    }

    const qreal barWidth = 4.0;
    const qreal gap = 3.0;
    const qreal total = kSegments * barWidth + (kSegments - 1) * gap;
    const qreal startX = (width() - total) / 2.0;
    const qreal barHeight = height() - 2.0;

    painter.setPen(Qt::NoPen);
    for (int i = 0; i < kSegments; ++i) {
        QColor barColor = QColor(QStringLiteral("#E4E9F1"));
        if (i < active) {
            if (i <= 3) {
                barColor = color::Success;
            } else if (i == 4) {
                barColor = color::Warning;
            } else {
                barColor = color::Danger;
            }
        }
        painter.setBrush(barColor);
        const QRectF bar(startX + i * (barWidth + gap), 1.0, barWidth, barHeight);
        painter.drawRoundedRect(bar, 2.0, 2.0);
    }
}

} // 命名空间 labbeam::ui
