#include "infobar.h"

#include "icons.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>

namespace labbeam::ui {

InfoBar::InfoBar(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("errorInfoBar"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setVisible(false);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 10, 8, 10);
    layout->setSpacing(10);

    iconLabel_ = new QLabel(this);
    iconLabel_->setPixmap(iconPixmap(Icon::Warning, color::Danger, 18));
    iconLabel_->setFixedSize(18, 18);
    iconLabel_->setStyleSheet(QStringLiteral("background:transparent;"));
    iconLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    messageLabel_ = new QLabel(this);
    messageLabel_->setTextFormat(Qt::RichText);
    messageLabel_->setWordWrap(true);
    messageLabel_->setFont(uiFont(12, 400, false));
    messageLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    messageLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    messageLabel_->setStyleSheet(QStringLiteral("background:transparent;"));

    closeButton_ = new QPushButton(this);
    closeButton_->setObjectName(QStringLiteral("infoBarCloseButton"));
    closeButton_->setProperty("variant", "ghost");
    closeButton_->setIcon(ui::icon(Icon::Close, color::Text3, 16));
    closeButton_->setIconSize(QSize(16, 16));
    closeButton_->setFixedSize(28, 28);
    closeButton_->setCursor(Qt::PointingHandCursor);
    closeButton_->setToolTip(QStringLiteral("关闭错误提示"));
    closeButton_->setAccessibleName(QStringLiteral("关闭错误提示"));
    closeButton_->setFocusPolicy(Qt::StrongFocus);
    connect(closeButton_, &QPushButton::clicked, this, [this]() { clear(); });

    layout->addWidget(iconLabel_, 0, Qt::AlignTop);
    layout->addWidget(messageLabel_, 1);
    layout->addWidget(closeButton_, 0, Qt::AlignTop);
}

void InfoBar::showError(const QString& title, const QString& message)
{
    title_ = title;
    message_ = message;
    hasError_ = true;

    const QString html = QStringLiteral("<span style=\"color:#991B1B;font-weight:600;\">%1</span>"
                                        "&nbsp;&nbsp;<span style=\"color:#7F1D1D;\">%2</span>")
                             .arg(title.toHtmlEscaped(), message.toHtmlEscaped());
    messageLabel_->setText(html);
    setToolTip(message);
    setAccessibleName(QStringLiteral("错误提示：%1，%2").arg(title, message));
    setVisible(true);
    updateGeometry();
}

void InfoBar::clear()
{
    hasError_ = false;
    title_.clear();
    message_.clear();
    messageLabel_->clear();
    setVisible(false);
}

void InfoBar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(QColor(QStringLiteral("#FAD4D4")), 1.0));
    painter.setBrush(QColor(QStringLiteral("#FEF2F2")));
    painter.drawRoundedRect(box, 12.0, 12.0);
}

} // 命名空间 labbeam::ui
