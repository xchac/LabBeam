#pragma once

#include "metrics.h"

#include <QWidget>

class QLabel;

namespace labbeam::ui {

class ElidedLabel;
class SparklineWidget;

// 一张概览卡：色点 + 标题 + 语境标签、大数字 + 单位、副标题
// 和柔和面积曲线。表面自绘（白底、16px 圆角、细边）；文字与图表
// 都是子控件，因此文本可选中、可被辅助功能读取，更新开销也低。
class MetricCard : public QWidget {
    Q_OBJECT

public:
    explicit MetricCard(const QString& id, QWidget* parent = nullptr);

    QString id() const { return id_; }
    QString title() const { return title_; }
    void setView(const MetricView& view);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void customizeRequested();
    void hideRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void applyValueFont(int pixelSize);

    QString id_;
    QString title_;
    ElidedLabel* titleLabel_ = nullptr;
    QLabel* tagLabel_ = nullptr;
    QLabel* valueLabel_ = nullptr;
    QLabel* unitLabel_ = nullptr;
    ElidedLabel* subtitleLabel_ = nullptr;
    SparklineWidget* spark_ = nullptr;
    QLabel* dot_ = nullptr;
    int valuePixelSize_ = -1;
    bool hover_ = false;
};

} // 命名空间 labbeam::ui
