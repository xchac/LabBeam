#include "apptitlebar.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QSizePolicy>

namespace labbeam::ui {
namespace {

// 标题栏窗口按钮的图形类型（最小化 / 最大化 / 还原 / 关闭）。
enum class CaptionGlyph { Minimize, Maximize, Restore, Close };

// 自绘窗口控制按钮。悬停时最小化/最大化显示浅灰圆角底，关闭显示系统红底白叉；
// 不使用 QSS/QIcon，避免不同主题下颜色不一致。尺寸与标题栏高度匹配。
class CaptionButton final : public QAbstractButton {
public:
    explicit CaptionButton(CaptionGlyph glyph, QWidget* parent = nullptr)
        : QAbstractButton(parent), glyph_(glyph)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(46, 32);
        setAttribute(Qt::WA_Hover, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAutoFillBackground(false);
    }

    void setGlyph(CaptionGlyph glyph)
    {
        if (glyph_ == glyph) {
            return;
        }
        glyph_ = glyph;
        update();
    }

    QSize sizeHint() const override { return QSize(46, 32); }

protected:
    void enterEvent(QEnterEvent* event) override
    {
        QAbstractButton::enterEvent(event);
        update();
    }

    void leaveEvent(QEvent* event) override
    {
        QAbstractButton::leaveEvent(event);
        update();
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool close = glyph_ == CaptionGlyph::Close;
        const bool hot = underMouse();
        const bool down = isDown();
        if (hot || down) {
            QColor fill;
            if (close) {
                fill = down ? QColor(QStringLiteral("#C50F1F")) : QColor(QStringLiteral("#E81123"));
            } else {
                fill = down ? QColor(QStringLiteral("#D9E1EC")) : QColor(QStringLiteral("#E8EDF5"));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawRoundedRect(QRectF(rect()).adjusted(3, 3, -3, -3), 6, 6);
        }

        const QColor ink = (close && (hot || down)) ? QColor(QStringLiteral("#FFFFFF"))
                                                     : QColor(QStringLiteral("#3F4A5A"));
        QPen pen(ink);
        pen.setWidthF(1.35);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        const qreal cx = width() / 2.0;
        const qreal cy = height() / 2.0;
        switch (glyph_) {
        case CaptionGlyph::Minimize:
            p.drawLine(QPointF(cx - 5.0, cy + 0.5), QPointF(cx + 5.0, cy + 0.5));
            break;
        case CaptionGlyph::Maximize:
            p.drawRect(QRectF(cx - 5.0, cy - 5.0, 10.0, 10.0));
            break;
        case CaptionGlyph::Restore: {
            // 两个错位方框表示“还原”；与 Windows 11 的还原图标语义一致。
            p.drawRect(QRectF(cx - 2.5, cy - 5.0, 7.5, 7.5));
            p.drawLine(QPointF(cx - 5.0, cy - 2.5), QPointF(cx - 5.0, cy + 5.0));
            p.drawLine(QPointF(cx - 5.0, cy + 5.0), QPointF(cx + 2.5, cy + 5.0));
            break;
        }
        case CaptionGlyph::Close:
            p.drawLine(QPointF(cx - 4.5, cy - 4.5), QPointF(cx + 4.5, cy + 4.5));
            p.drawLine(QPointF(cx + 4.5, cy - 4.5), QPointF(cx - 4.5, cy + 4.5));
            break;
        }
    }

private:
    CaptionGlyph glyph_;
};

} // 匿名命名空间

AppTitleBar::AppTitleBar(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("appTitleBar"));
    setFixedHeight(52);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_StyledBackground, false);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(20, 0, 8, 0);
    row->setSpacing(0);

    leading_ = new QHBoxLayout();
    leading_->setContentsMargins(0, 0, 0, 0);
    leading_->setSpacing(8);
    trailing_ = new QHBoxLayout();
    trailing_->setContentsMargins(0, 0, 0, 0);
    trailing_->setSpacing(8);

    row->addLayout(leading_);
    row->addStretch(1);
    row->addLayout(trailing_);
    row->addSpacing(14);

    auto* minimize = new CaptionButton(CaptionGlyph::Minimize, this);
    minimize->setObjectName(QStringLiteral("titleBarMinimize"));
    minimize->setToolTip(QStringLiteral("最小化"));
    minimize->setAccessibleName(QStringLiteral("最小化"));

    auto* maximize = new CaptionButton(CaptionGlyph::Maximize, this);
    maximize->setObjectName(QStringLiteral("titleBarMaximize"));
    maximize->setToolTip(QStringLiteral("最大化"));
    maximize->setAccessibleName(QStringLiteral("最大化"));

    auto* close = new CaptionButton(CaptionGlyph::Close, this);
    close->setObjectName(QStringLiteral("titleBarClose"));
    close->setToolTip(QStringLiteral("关闭"));
    close->setAccessibleName(QStringLiteral("关闭"));

    connect(minimize, &QAbstractButton::clicked, this, &AppTitleBar::minimizeRequested);
    connect(maximize, &QAbstractButton::clicked, this, &AppTitleBar::maximizeRestoreRequested);
    connect(close, &QAbstractButton::clicked, this, &AppTitleBar::closeRequested);

    row->addWidget(minimize, 0, Qt::AlignVCenter);
    row->addSpacing(2);
    row->addWidget(maximize, 0, Qt::AlignVCenter);
    row->addSpacing(2);
    row->addWidget(close, 0, Qt::AlignVCenter);

    minimizeButton_ = minimize;
    maximizeButton_ = maximize;
    closeButton_ = close;
}

void AppTitleBar::addLeading(QWidget* widget)
{
    if (!widget) {
        return;
    }
    widget->setParent(this);
    leading_->addWidget(widget, 0, Qt::AlignVCenter);
}

void AppTitleBar::addTrailing(QWidget* widget)
{
    if (!widget) {
        return;
    }
    widget->setParent(this);
    trailing_->addWidget(widget, 0, Qt::AlignVCenter);
}

void AppTitleBar::setMaximizedState(bool maximized)
{
    auto* button = static_cast<CaptionButton*>(maximizeButton_);
    if (!button) {
        return;
    }
    button->setGlyph(maximized ? CaptionGlyph::Restore : CaptionGlyph::Maximize);
    const QString tip = maximized ? QStringLiteral("还原") : QStringLiteral("最大化");
    button->setToolTip(tip);
    button->setAccessibleName(tip);
}

bool AppTitleBar::isCaptionPoint(const QPoint& windowPoint) const
{
    const QPoint local = mapFrom(window(), windowPoint);
    if (!rect().contains(local)) {
        return false;
    }
    QWidget* child = childAt(local);
    while (child && child != this) {
        if (qobject_cast<QAbstractButton*>(child) || child->property("appTitleBarInteractive").toBool()) {
            return false;
        }
        child = child->parentWidget();
    }
    return true;
}

} // 命名空间 labbeam::ui
