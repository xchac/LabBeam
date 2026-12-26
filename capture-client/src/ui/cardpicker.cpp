#include "cardpicker.h"

#include "elidedlabel.h"
#include "theme.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace labbeam::ui {
namespace {

constexpr int kMaxCards = 8;
constexpr int kMinCards = 1;

class PickerRow : public QCheckBox {
public:
    explicit PickerRow(const MetricDescriptor& descriptor, QWidget* parent = nullptr)
        : QCheckBox(parent)
        , id_(descriptor.id)
        , title_(descriptor.title)
        , description_(descriptor.description)
        , badge_(descriptor.badge)
        , hue_(hueColor(descriptor.hue))
        , selectable_(descriptor.selectable)
    {
        setText(descriptor.title + (descriptor.badge.isEmpty() ? QString() : QStringLiteral("（%1）").arg(descriptor.badge)));
        setAccessibleName(text());
        setAccessibleDescription(descriptor.description);
        setToolTip(descriptor.description);
        setAttribute(Qt::WA_Hover, true);
        setCursor(selectable_ ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setFocusPolicy(selectable_ ? Qt::StrongFocus : Qt::NoFocus);
        setFixedHeight(32);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (!selectable_) {
            setEnabled(false);
        }
    }

    QString id() const { return id_; }
    bool isSelectable() const { return selectable_; }

    QSize sizeHint() const override
    {
        const QFontMetrics metrics(uiFont(12, 500, false));
        int width = 56 + metrics.horizontalAdvance(title_) + 18;
        if (!badge_.isEmpty()) {
            width += QFontMetrics(uiFont(11, 600, false)).horizontalAdvance(badge_) + 12;
        }
        return QSize(qMax(160, width), 32);
    }
    QSize minimumSizeHint() const override { return QSize(140, 32); }

protected:
    // 让整行都可点击：QCheckBox 默认的命中区域只覆盖样式计算出的
    // 指示器/文本矩形，而自绘行并不使用该矩形。
    bool hitButton(const QPoint& pos) const override { return rect().contains(pos); }

    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const bool enabled = isEnabled() && selectable_;
        const bool checked = isChecked();
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        if (hover_ && enabled) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#F4F6FA")));
            painter.drawRoundedRect(box, 8.0, 8.0);
        }
        if (hasFocus() && enabled) {
            painter.setPen(QPen(QColor(37, 99, 235, 130), 1.4));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);
        }

        // 开关：左侧 30 x 18。
        const QRectF track(3.0, (height() - 18.0) / 2.0, 30.0, 18.0);
        QColor trackColor;
        if (!enabled) {
            trackColor = checked ? QColor(QStringLiteral("#B9CCF3")) : QColor(QStringLiteral("#E2E8F0"));
        } else if (checked) {
            trackColor = hover_ ? color::AccentHover : color::Accent;
        } else {
            trackColor = hover_ ? QColor(QStringLiteral("#B8C3D2")) : color::BorderStrong;
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(trackColor);
        painter.drawRoundedRect(track, 9.0, 9.0);
        const qreal knob = 14.0;
        const qreal knobX = checked ? track.right() - knob - 2.0 : track.left() + 2.0;
        painter.setBrush(QColor(15, 23, 42, 24));
        painter.drawEllipse(QRectF(knobX, track.top() + 2.0, knob, knob).translated(0.0, 0.5));
        painter.setBrush(QColor(255, 255, 255, enabled ? 255 : 190));
        painter.drawEllipse(QRectF(knobX, track.top() + 2.0, knob, knob));

        // 色点。
        painter.setBrush(enabled ? hue_ : QColor(hue_.red(), hue_.green(), hue_.blue(), 90));
        painter.drawEllipse(QPointF(45.0, height() / 2.0), 4.0, 4.0);

        // 标题。
        painter.setFont(uiFont(12, 500, false));
        painter.setPen(enabled ? color::Text : color::Text4);
        const qreal rightLimit = width() - (badge_.isEmpty() ? 8.0 : 8.0 + QFontMetrics(uiFont(11, 600, false)).horizontalAdvance(badge_) + 14.0);
        const QRectF textRect(56.0, 0.0, qMax(10.0, rightLimit - 56.0), height());
        const QString shown = QFontMetrics(painter.font()).elidedText(title_, Qt::ElideRight, static_cast<int>(textRect.width()));
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, shown);

        if (!badge_.isEmpty()) {
            QFont badgeFont = uiFont(11, 600, false);
            painter.setFont(badgeFont);
            const int badgeWidth = QFontMetrics(badgeFont).horizontalAdvance(badge_) + 10;
            const QRectF badgeRect(width() - 6.0 - badgeWidth, (height() - 18.0) / 2.0, badgeWidth, 18.0);
            painter.setPen(Qt::NoPen);
            painter.setBrush(color::WarningSoft);
            painter.drawRoundedRect(badgeRect, 6.0, 6.0);
            painter.setPen(color::WarningInk);
            painter.drawText(badgeRect, Qt::AlignCenter, badge_);
        }
    }

    void enterEvent(QEnterEvent* event) override
    {
        hover_ = true;
        update();
        QCheckBox::enterEvent(event);
    }
    void leaveEvent(QEvent* event) override
    {
        hover_ = false;
        update();
        QCheckBox::leaveEvent(event);
    }
    void focusInEvent(QFocusEvent* event) override
    {
        QCheckBox::focusInEvent(event);
        update();
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        QCheckBox::focusOutEvent(event);
        update();
    }

private:
    QString id_;
    QString title_;
    QString description_;
    QString badge_;
    QColor hue_;
    bool selectable_ = true;
    bool hover_ = false;
};

QLabel* makeLabel(const QString& text, int px, int weight, const QColor& color, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setFont(uiFont(px, weight, false));
    label->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color.name()));
    return label;
}

} // 匿名命名空间

CardPickerPopover::CardPickerPopover(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("cardPickerPopover"));
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFrameShape(QFrame::NoFrame);
    setStyleSheet(appStyleSheet());

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(26, 24, 26, 22);
    root->setSpacing(0);

    auto* header = new QHBoxLayout();
    header->setSpacing(8);
    QLabel* title = makeLabel(QStringLiteral("显示卡片"), 14, 600, color::Text, this);
    countLabel_ = makeLabel(QString(), 11, 400, color::Text3, this);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(countLabel_);
    root->addLayout(header);
    root->addSpacing(6);

    hintLabel_ = makeLabel(QStringLiteral("选择要在概览中显示的指标，最多 8 张；选择立即生效并自动保存。"),
                           11, 400, color::Text3, this);
    hintLabel_->setWordWrap(true);
    hintLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    root->addWidget(hintLabel_);
    root->addSpacing(12);

    const QVector<MetricDescriptor>& catalog = metricCatalog();
    auto addGroup = [&](QVBoxLayout* column, const QString& group) {
        bool first = true;
        for (const MetricDescriptor& descriptor : catalog) {
            if (descriptor.group != group) {
                continue;
            }
            if (first) {
                QLabel* groupLabel = makeLabel(group, 11, 600, color::Text3, this);
                groupLabel->setContentsMargins(2, 0, 0, 0);
                column->addWidget(groupLabel);
                column->addSpacing(4);
                first = false;
            }
            auto* row = new PickerRow(descriptor, this);
            rows_.insert(descriptor.id, row);
            orderedRows_.append(row);
            connect(row, &QCheckBox::toggled, this, [this, id = descriptor.id](bool checked) {
                onRowToggled(id, checked);
            });
            column->addWidget(row);
        }
    };

    auto* columns = new QHBoxLayout();
    columns->setSpacing(14);
    auto* left = new QVBoxLayout();
    left->setSpacing(0);
    auto* right = new QVBoxLayout();
    right->setSpacing(0);
    addGroup(left, QStringLiteral("画面"));
    addGroup(right, QStringLiteral("输出"));
    right->addSpacing(8);
    addGroup(right, QStringLiteral("音频"));
    left->addStretch(1);
    right->addStretch(1);
    columns->addLayout(left, 1);
    columns->addLayout(right, 1);
    root->addLayout(columns);
    root->addSpacing(12);

    auto* footer = new QHBoxLayout();
    footer->setSpacing(8);
    auto* resetButton = new QPushButton(QStringLiteral("恢复默认"), this);
    resetButton->setProperty("variant", "ghost");
    resetButton->setFixedHeight(30);
    resetButton->setCursor(Qt::PointingHandCursor);
    resetButton->setObjectName(QStringLiteral("cardPickerResetButton"));
    auto* doneButton = new QPushButton(QStringLiteral("完成"), this);
    doneButton->setProperty("small", true);
    doneButton->setFixedSize(64, 30);
    doneButton->setCursor(Qt::PointingHandCursor);
    doneButton->setObjectName(QStringLiteral("cardPickerDoneButton"));
    footer->addWidget(resetButton);
    footer->addStretch(1);
    footer->addWidget(doneButton);
    root->addLayout(footer);

    connect(resetButton, &QPushButton::clicked, this, &CardPickerPopover::resetRequested);
    connect(doneButton, &QPushButton::clicked, this, [this]() { hide(); });

    setSelection(defaultCardIds());
}

void CardPickerPopover::setSelection(const QStringList& ids)
{
    selection_ = normalizeCardSelection(ids);
    refreshRows();
}

void CardPickerPopover::onRowToggled(const QString& id, bool checked)
{
    QStringList wanted = selection_;
    if (checked) {
        if (selection_.size() >= kMaxCards || selection_.contains(id)) {
            refreshRows();
            return;
        }
        wanted.append(id);
    } else {
        if (selection_.size() <= kMinCards) {
            refreshRows();
            return;
        }
        wanted.removeAll(id);
    }
    // 按目录顺序保留已选卡片，保证指标带顺序稳定。
    QSet<QString> set;
    for (const QString& item : wanted) {
        set.insert(item);
    }
    QStringList ordered;
    for (const MetricDescriptor& descriptor : metricCatalog()) {
        if (descriptor.selectable && set.contains(descriptor.id)) {
            ordered.append(descriptor.id);
        }
    }
    if (ordered.isEmpty()) {
        ordered = defaultCardIds();
    }
    selection_ = ordered;
    refreshRows();
    emit selectionChanged(selection_);
}

void CardPickerPopover::refreshRows()
{
    const int count = selection_.size();
    for (const MetricDescriptor& descriptor : metricCatalog()) {
        QCheckBox* row = rows_.value(descriptor.id);
        if (!row) {
            continue;
        }
        const bool selected = selection_.contains(descriptor.id);
        {
            QSignalBlocker blocker(row);
            row->setChecked(selected);
        }
        auto* pickerRow = static_cast<PickerRow*>(row);
        bool enabled = pickerRow->isSelectable();
        QString tooltip = descriptor.description;
        if (enabled) {
            if (!selected && count >= kMaxCards) {
                enabled = false;
                tooltip += QStringLiteral("\n最多显示 8 张卡片，请先取消一张。");
            } else if (selected && count <= kMinCards) {
                enabled = false;
                tooltip += QStringLiteral("\n至少保留 1 张卡片。");
            }
        }
        row->setEnabled(enabled);
        row->setToolTip(tooltip);
    }
    refreshCount();
    adjustSize();
}

void CardPickerPopover::refreshCount()
{
    if (countLabel_) {
        countLabel_->setText(QStringLiteral("已选 %1 / %2").arg(selection_.size()).arg(kMaxCards));
    }
}

void CardPickerPopover::popupAt(QWidget* anchor)
{
    if (!anchor) {
        return;
    }
    adjustSize();
    const QSize popupSize = sizeHint().expandedTo(minimumSizeHint());
    const QPoint anchorBottom = anchor->mapToGlobal(QPoint(anchor->width(), anchor->height()));
    int x = anchorBottom.x() - popupSize.width();
    int y = anchorBottom.y() + 8;

    QScreen* screen = QGuiApplication::screenAt(anchor->mapToGlobal(anchor->rect().center()));
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen) {
        const QRect available = screen->availableGeometry();
        x = qBound(available.left() + 8, x, available.right() - popupSize.width() - 8);
        y = qBound(available.top() + 8, y, available.bottom() - popupSize.height() - 8);
    }
    move(x, y);
    show();
    raise();
    for (QCheckBox* row : orderedRows_) {
        if (row->isEnabled()) {
            row->setFocus(Qt::PopupFocusReason);
            break;
        }
    }
}

void CardPickerPopover::mousePressEvent(QMouseEvent* event)
{
    // 接受空白区域或禁用行上的按下事件，使 Qt::Popup 保持打开
    // （只有点击面板外部、Esc、「完成」或明确的操作才会关闭它）。
    event->accept();
}

void CardPickerPopover::mouseReleaseEvent(QMouseEvent* event)
{
    event->accept();
}

void CardPickerPopover::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

void CardPickerPopover::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF card = QRectF(rect()).adjusted(10.0, 10.0, -10.0, -10.0);
    painter.setPen(Qt::NoPen);
    static const int alphas[] = {16, 11, 7, 4};
    for (int i = 0; i < 4; ++i) {
        const qreal grow = static_cast<qreal>(i + 1) * 1.2;
        const QRectF shadow = card.adjusted(-grow, -grow + 2.5, grow, grow + 2.5);
        painter.setBrush(QColor(15, 23, 42, alphas[i]));
        painter.drawRoundedRect(shadow, 14.0 + grow, 14.0 + grow);
    }
    painter.setPen(QPen(color::Border, 1.0));
    painter.setBrush(color::Surface);
    painter.drawRoundedRect(card, 14.0, 14.0);
}

} // 命名空间 labbeam::ui
