#include "apptabbar.h"

#include "theme.h"

#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QResizeEvent>

namespace labbeam::ui {

namespace {
constexpr int kTabHeight = 42;
constexpr int kSidePadding = 18;
constexpr int kTabGap = 4;
constexpr int kAnimationMs = 200;
} // 匿名命名空间

AppTabBar::AppTabBar(const QStringList& tabs, QWidget* parent)
    : QWidget(parent)
    , tabs_(tabs)
{
    setObjectName(QStringLiteral("appTabBar"));
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setFixedHeight(kTabHeight);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("页面导航"));

    anim_ = new QPropertyAnimation(this, "indicatorPos", this);
    anim_->setDuration(kAnimationMs);
    anim_->setEasingCurve(QEasingCurve::OutCubic);

    relayoutRects();
    current_ = 0;
    indicatorPos_ = targetPos();
}

QSize AppTabBar::sizeHint() const
{
    return QSize(rects_.isEmpty() ? 360 : rects_.last().right() + 4, kTabHeight);
}

QSize AppTabBar::minimumSizeHint() const
{
    return sizeHint();
}

void AppTabBar::relayoutRects()
{
    const QFont font = uiFont(14, 600);
    const QFontMetrics metrics(font);
    rects_.clear();
    qreal x = 0.0;
    for (const QString& tab : tabs_) {
        const int textWidth = metrics.horizontalAdvance(tab);
        const int width = textWidth + kSidePadding * 2;
        rects_.append(QRect(qRound(x), 0, width, height() > 0 ? height() : kTabHeight));
        x += width + kTabGap;
    }
}

qreal AppTabBar::targetPos() const
{
    if (current_ < 0 || current_ >= rects_.size()) {
        return 0.0;
    }
    return rects_.at(current_).x() + kSidePadding;
}

qreal AppTabBar::underlineWidth() const
{
    if (current_ < 0 || current_ >= rects_.size()) {
        return 0.0;
    }
    return rects_.at(current_).width() - kSidePadding * 2;
}

int AppTabBar::tabAt(const QPoint& pos) const
{
    for (int i = 0; i < rects_.size(); ++i) {
        if (rects_.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void AppTabBar::setIndicatorPos(qreal pos)
{
    if (qFuzzyCompare(indicatorPos_ + 1.0, pos + 1.0)) {
        return;
    }
    indicatorPos_ = pos;
    update();
}

void AppTabBar::setCurrentIndex(int index, bool animate)
{
    if (tabs_.isEmpty()) {
        return;
    }
    index = qBound(0, index, tabs_.size() - 1);
    const bool changed = index != current_;
    current_ = index;
    const qreal target = targetPos();

    if (!animate || !isVisible() || rects_.isEmpty()) {
        anim_->stop();
        setIndicatorPos(target);
        update();
    } else if (!qFuzzyCompare(indicatorPos_ + 1.0, target + 1.0)) {
        // 从当前动画位置出发，保证快速连续切换不跳变。
        anim_->stop();
        anim_->setStartValue(indicatorPos_);
        anim_->setEndValue(target);
        anim_->start();
    }
    if (changed) {
        update();
        emit currentChanged(index);
    }
}

void AppTabBar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    for (int i = 0; i < rects_.size(); ++i) {
        const bool selected = i == current_;
        const bool hovered = i == hover_;
        QFont font = uiFont(14, selected ? 600 : 500);
        painter.setFont(font);
        QColor color = color::Text2;
        if (selected) {
            color = color::Text;
        } else if (hovered) {
            color = color::Text;
        }
        painter.setPen(color);
        const QRect r = rects_.at(i);
        painter.drawText(r.adjusted(kSidePadding, 0, -kSidePadding, -3), Qt::AlignVCenter | Qt::AlignLeft, tabs_.at(i));
    }

    // 选中下划线：水平滑动。
    if (current_ >= 0 && current_ < rects_.size()) {
        const qreal y = height() - 4.0;
        QRectF bar(indicatorPos_, y, underlineWidth(), 3.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color::Accent);
        painter.drawRoundedRect(bar, 1.5, 1.5);

        if (hasFocus()) {
            painter.setPen(QPen(QColor(37, 99, 235, 90), 1.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(rects_.at(current_).adjusted(2, 4, -2, -8)), 7.0, 7.0);
        }
    }
}

void AppTabBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        const int index = tabAt(event->pos());
        if (index >= 0) {
            setFocus(Qt::MouseFocusReason);
            setCurrentIndex(index, true);
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void AppTabBar::mouseMoveEvent(QMouseEvent* event)
{
    const int index = tabAt(event->pos());
    if (index != hover_) {
        hover_ = index;
        setCursor(index >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void AppTabBar::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    if (hover_ != -1) {
        hover_ = -1;
        update();
    }
}

void AppTabBar::keyPressEvent(QKeyEvent* event)
{
    int next = current_;
    switch (event->key()) {
    case Qt::Key_Left:
        next = qMax(0, current_ - 1);
        break;
    case Qt::Key_Right:
        next = qMin(tabs_.size() - 1, current_ + 1);
        break;
    case Qt::Key_Home:
        next = 0;
        break;
    case Qt::Key_End:
        next = tabs_.size() - 1;
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    if (next != current_) {
        setCurrentIndex(next, true);
    }
    event->accept();
}

void AppTabBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    relayoutRects();
    // 窗口尺寸变化时直接落位，不从旧位置滑过来。
    anim_->stop();
    setIndicatorPos(targetPos());
    update();
}

} // 命名空间 labbeam::ui
