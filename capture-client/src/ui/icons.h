#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

class QPainter;
class QRectF;

namespace labbeam::ui {

enum class Icon {
    Brand,
    Play,
    Stop,
    Record,
    Folder,
    Sliders,
    ChevronDown,
    Close,
    Crop,
    Mic,
    Warning,
    Check,
    Activity,
    Timer,
    Broadcast,
    FrameDrop,
    Volume,
    Copy,
    Refresh,
    FileText,
    Info,
    Search,
    Layers,
};

// 在 rect 内绘制 16 单位网格图标；不需要图片资源或图标字体。
void paintIcon(QPainter& painter, Icon icon, const QColor& color, const QRectF& rect);

// 基于 paintIcon 生成适配 DPR 的 pixmap / QIcon（1x + 2x pixmap）。
QPixmap iconPixmap(Icon icon, const QColor& color, int logicalSize = 16);
QIcon icon(Icon icon, const QColor& color, int logicalSize = 16);

} // 命名空间 labbeam::ui
