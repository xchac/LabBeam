#include "icons.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace labbeam::ui {

void paintIcon(QPainter& p, Icon icon, const QColor& color, const QRectF& rect)
{
    if (rect.width() <= 0.0 || rect.height() <= 0.0) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    if (icon == Icon::Brand) {
        const qreal side = qMin(rect.width(), rect.height());
        const QRectF box(rect.center().x() - side / 2.0, rect.center().y() - side / 2.0, side, side);
        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, QColor(QStringLiteral("#3B82F6")));
        gradient.setColorAt(1.0, QColor(QStringLiteral("#1D4ED8")));
        p.setPen(Qt::NoPen);
        p.setBrush(gradient);
        p.drawRoundedRect(box, side * 0.27, side * 0.27);

        const qreal scale = side / 16.0;
        p.translate(box.topLeft());
        p.scale(scale, scale);
        QPen white(QColor(255, 255, 255, 242));
        white.setWidthF(1.7);
        white.setCapStyle(Qt::RoundCap);
        white.setJoinStyle(Qt::RoundJoin);
        p.setPen(white);
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(4.2, 7.0), QPointF(4.2, 5.2));
        p.drawLine(QPointF(4.2, 5.2), QPointF(6.0, 5.2));
        p.drawLine(QPointF(10.0, 5.2), QPointF(11.8, 5.2));
        p.drawLine(QPointF(11.8, 5.2), QPointF(11.8, 7.0));
        p.drawLine(QPointF(11.8, 9.0), QPointF(11.8, 10.8));
        p.drawLine(QPointF(11.8, 10.8), QPointF(10.0, 10.8));
        p.drawLine(QPointF(6.0, 10.8), QPointF(4.2, 10.8));
        p.drawLine(QPointF(4.2, 10.8), QPointF(4.2, 9.0));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 250));
        p.drawEllipse(QPointF(8.0, 8.0), 1.45, 1.45);
        p.restore();
        return;
    }

    const qreal scale = qMin(rect.width(), rect.height()) / 16.0;
    p.translate(rect.center().x() - 8.0 * scale, rect.center().y() - 8.0 * scale);
    p.scale(scale, scale);

    QPen pen(color);
    pen.setWidthF(1.6);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (icon) {
    case Icon::Play: {
        QPainterPath path;
        path.moveTo(5.0, 3.1);
        path.lineTo(12.9, 8.0);
        path.lineTo(5.0, 12.9);
        path.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(path);
        break;
    }
    case Icon::Stop: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(4.3, 4.3, 7.4, 7.4), 1.8, 1.8);
        break;
    }
    case Icon::Record: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(8.0, 8.0), 4.1, 4.1);
        break;
    }
    case Icon::Folder: {
        QPainterPath path;
        path.moveTo(2.2, 5.0);
        path.lineTo(2.2, 11.8);
        path.quadTo(2.2, 13.0, 3.4, 13.0);
        path.lineTo(12.6, 13.0);
        path.quadTo(13.8, 13.0, 13.8, 11.8);
        path.lineTo(13.8, 6.3);
        path.quadTo(13.8, 5.1, 12.6, 5.1);
        path.lineTo(8.2, 5.1);
        path.lineTo(7.0, 3.9);
        path.lineTo(3.4, 3.9);
        path.quadTo(2.2, 3.9, 2.2, 5.0);
        p.drawPath(path);
        break;
    }
    case Icon::Sliders: {
        p.setPen(pen);
        p.drawLine(QPointF(2.4, 4.2), QPointF(13.6, 4.2));
        p.drawLine(QPointF(2.4, 8.0), QPointF(13.6, 8.0));
        p.drawLine(QPointF(2.4, 11.8), QPointF(13.6, 11.8));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(6.0, 4.2), 1.75, 1.75);
        p.drawEllipse(QPointF(10.2, 8.0), 1.75, 1.75);
        p.drawEllipse(QPointF(5.2, 11.8), 1.75, 1.75);
        break;
    }
    case Icon::ChevronDown: {
        QPainterPath path;
        path.moveTo(4.3, 6.2);
        path.lineTo(8.0, 9.9);
        path.lineTo(11.7, 6.2);
        p.drawPath(path);
        break;
    }
    case Icon::Close: {
        p.drawLine(QPointF(3.9, 3.9), QPointF(12.1, 12.1));
        p.drawLine(QPointF(12.1, 3.9), QPointF(3.9, 12.1));
        break;
    }
    case Icon::Crop: {
        QPainterPath path;
        path.moveTo(3.0, 6.2);
        path.lineTo(3.0, 5.2);
        path.quadTo(3.0, 3.0, 5.2, 3.0);
        path.lineTo(6.2, 3.0);
        path.moveTo(9.8, 3.0);
        path.lineTo(10.8, 3.0);
        path.quadTo(13.0, 3.0, 13.0, 5.2);
        path.lineTo(13.0, 6.2);
        path.moveTo(13.0, 9.8);
        path.lineTo(13.0, 10.8);
        path.quadTo(13.0, 13.0, 10.8, 13.0);
        path.lineTo(9.8, 13.0);
        path.moveTo(6.2, 13.0);
        path.lineTo(5.2, 13.0);
        path.quadTo(3.0, 13.0, 3.0, 10.8);
        path.lineTo(3.0, 9.8);
        p.drawPath(path);
        break;
    }
    case Icon::Mic: {
        p.drawRoundedRect(QRectF(5.9, 2.1, 4.2, 7.2), 2.1, 2.1);
        QPainterPath arc;
        arc.moveTo(3.5, 7.7);
        arc.cubicTo(3.5, 10.2, 5.5, 12.2, 8.0, 12.2);
        arc.cubicTo(10.5, 12.2, 12.5, 10.2, 12.5, 7.7);
        p.drawPath(arc);
        p.drawLine(QPointF(8.0, 12.2), QPointF(8.0, 13.9));
        p.drawLine(QPointF(5.6, 13.9), QPointF(10.4, 13.9));
        break;
    }
    case Icon::Warning: {
        QPainterPath path;
        path.moveTo(8.0, 2.7);
        path.lineTo(13.9, 12.7);
        path.lineTo(2.1, 12.7);
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(QPointF(8.0, 6.2), QPointF(8.0, 9.3));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(8.0, 11.15), 0.85, 0.85);
        break;
    }
    case Icon::Check: {
        QPainterPath path;
        path.moveTo(3.2, 8.3);
        path.lineTo(6.5, 11.5);
        path.lineTo(12.8, 4.8);
        p.drawPath(path);
        break;
    }
    case Icon::Activity: {
        QPainterPath path;
        path.moveTo(1.8, 8.6);
        path.lineTo(4.6, 8.6);
        path.lineTo(6.2, 4.2);
        path.lineTo(8.6, 11.8);
        path.lineTo(10.4, 7.2);
        path.lineTo(11.8, 8.6);
        path.lineTo(14.2, 8.6);
        p.drawPath(path);
        break;
    }
    case Icon::Timer: {
        p.drawEllipse(QPointF(8.0, 8.4), 5.0, 5.0);
        p.drawLine(QPointF(6.6, 2.1), QPointF(9.4, 2.1));
        p.drawLine(QPointF(8.0, 8.4), QPointF(8.0, 5.5));
        p.drawLine(QPointF(8.0, 8.4), QPointF(10.2, 9.6));
        break;
    }
    case Icon::Broadcast: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(8.0, 8.0), 1.5, 1.5);
        p.setBrush(Qt::NoBrush);
        for (double radius : {3.9, 6.1}) {
            p.drawArc(QRectF(8.0 - radius, 8.0 - radius, radius * 2.0, radius * 2.0), -50 * 16, 100 * 16);
            p.drawArc(QRectF(8.0 - radius, 8.0 - radius, radius * 2.0, radius * 2.0), 130 * 16, 100 * 16);
        }
        break;
    }
    case Icon::FrameDrop: {
        p.drawRoundedRect(QRectF(2.4, 3.2, 11.2, 9.6), 1.8, 1.8);
        p.drawLine(QPointF(3.8, 4.4), QPointF(12.2, 11.6));
        break;
    }
    case Icon::Volume: {
        QPainterPath path;
        path.moveTo(2.4, 6.2);
        path.lineTo(4.9, 6.2);
        path.lineTo(7.9, 3.6);
        path.lineTo(7.9, 12.4);
        path.lineTo(4.9, 9.8);
        path.lineTo(2.4, 9.8);
        path.closeSubpath();
        p.drawPath(path);
        p.drawArc(QRectF(7.2, 5.6, 4.4, 4.8), -55 * 16, 110 * 16);
        p.drawArc(QRectF(6.6, 3.6, 7.6, 8.8), -50 * 16, 100 * 16);
        break;
    }
    case Icon::Copy: {
        p.drawRoundedRect(QRectF(5.4, 5.4, 7.4, 8.2), 1.5, 1.5);
        p.drawRoundedRect(QRectF(3.2, 2.4, 7.4, 8.2), 1.5, 1.5);
        break;
    }
    case Icon::Refresh: {
        p.drawArc(QRectF(2.8, 2.8, 10.4, 10.4), 50 * 16, 280 * 16);
        p.drawLine(QPointF(12.4, 3.6), QPointF(12.4, 6.6));
        p.drawLine(QPointF(12.4, 3.6), QPointF(9.4, 3.6));
        break;
    }
    case Icon::FileText: {
        p.drawRoundedRect(QRectF(3.6, 2.2, 8.8, 11.6), 1.8, 1.8);
        p.drawLine(QPointF(5.8, 5.8), QPointF(10.2, 5.8));
        p.drawLine(QPointF(5.8, 8.2), QPointF(10.2, 8.2));
        p.drawLine(QPointF(5.8, 10.6), QPointF(8.6, 10.6));
        break;
    }
    case Icon::Info: {
        p.drawEllipse(QPointF(8.0, 8.0), 5.6, 5.6);
        p.drawLine(QPointF(8.0, 7.4), QPointF(8.0, 11.0));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(8.0, 5.3), 0.9, 0.9);
        break;
    }
    case Icon::Search: {
        p.drawEllipse(QPointF(7.0, 7.0), 3.8, 3.8);
        p.drawLine(QPointF(9.9, 9.9), QPointF(13.2, 13.2));
        break;
    }
    case Icon::Layers: {
        p.drawRoundedRect(QRectF(2.6, 3.4, 10.8, 2.8), 1.2, 1.2);
        p.drawRoundedRect(QRectF(2.6, 6.6, 10.8, 2.8), 1.2, 1.2);
        p.drawRoundedRect(QRectF(2.6, 9.8, 10.8, 2.8), 1.2, 1.2);
        break;
    }
    case Icon::Brand:
        break;
    }
    p.restore();
}

QPixmap iconPixmap(Icon icon, const QColor& color, int logicalSize)
{
    const qreal dpr = 2.0;
    QPixmap pixmap(qRound(logicalSize * dpr), qRound(logicalSize * dpr));
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintIcon(painter, icon, color, QRectF(0, 0, logicalSize, logicalSize));
    painter.end();
    return pixmap;
}

QIcon icon(Icon icon, const QColor& color, int logicalSize)
{
    QIcon result;
    QPixmap small(logicalSize, logicalSize);
    small.fill(Qt::transparent);
    {
        QPainter painter(&small);
        paintIcon(painter, icon, color, QRectF(0, 0, logicalSize, logicalSize));
    }
    result.addPixmap(small);
    result.addPixmap(iconPixmap(icon, color, logicalSize));
    return result;
}

} // 命名空间 labbeam::ui
