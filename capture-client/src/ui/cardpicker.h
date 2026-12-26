#pragma once

#include "metrics.h"

#include <QFrame>
#include <QHash>
#include <QList>
#include <QStringList>

class QCheckBox;
class QLabel;

namespace labbeam::ui {

// 弹层：让用户选择概览指标带中显示哪些指标卡。每行是自绘开关
// （QCheckBox 子类）；选择立即生效并由 MainWindow 持久化。
// 数量限制：1..8 张。
class CardPickerPopover : public QFrame {
    Q_OBJECT

public:
    explicit CardPickerPopover(QWidget* parent = nullptr);

    void setSelection(const QStringList& ids);
    QStringList selection() const { return selection_; }
    void popupAt(QWidget* anchor);

signals:
    void selectionChanged(const QStringList& ids);
    void resetRequested();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void onRowToggled(const QString& id, bool checked);
    void refreshRows();
    void refreshCount();

    QHash<QString, QCheckBox*> rows_;
    QList<QCheckBox*> orderedRows_;
    QStringList selection_;
    QLabel* countLabel_ = nullptr;
    QLabel* hintLabel_ = nullptr;
};

} // 命名空间 labbeam::ui
