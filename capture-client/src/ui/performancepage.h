#pragma once

#include "metrics.h"
#include "performancechart.h"
#include "performanceobjectlist.h"

#include <QHash>
#include <QWidget>

class QGridLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTimer;

namespace labbeam::ui {

class SegmentedControl;

// 性能页：左侧为指标目录中的全部 12 个性能对象（紧凑行、可滚动、可拖拽
// 或按钮排序），右侧为对象标题、概览/详情切换、大图、真实统计网格与
// 口径说明。排序保存在 ui.ini 的 ui/performanceOrder；选中对象按 id 跟随。
class PerformancePage : public QWidget {
    Q_OBJECT

public:
    explicit PerformancePage(QWidget* parent = nullptr);

    // 应用持久化的排序（不触发 orderChanged）。
    void setOrder(const QStringList& order);
    QStringList order() const { return order_; }

    void setSnapshot(const QHash<QString, MetricView>& views, const MetricInputs& inputs, bool hasOutputSession);

    int currentObject() const { return order_.indexOf(selectedId_); }
    QString currentObjectId() const { return selectedId_; }
    void setCurrentObject(int index, bool animate = true);
    int currentMode() const { return mode_; }
    void setMode(int mode, bool animate = true);

signals:
    void orderChanged(const QStringList& order);
    void currentObjectChanged(int index);

private:
    struct Stat {
        QString label;
        QString value;
        QString suffix;
    };
    struct ObjectContent {
        QString title;
        QString subtitle;
        PerformanceChart::Config chart;
        QVector<Stat> stats;
        QVector<QPair<QString, QString>> details;
        QString overviewNote;
        QString detailNote;
    };

    void buildUi();
    void applySelectedObject();
    void moveItem(int from, int to);
    void moveSelected(int delta, bool toTop);
    void resetOrder();
    void ensureSelectedVisible();
    void updateOrderButtons();
    QVector<PerformanceObject> listObjects() const;
    ObjectContent contentFor(const QString& id) const;
    MetricView viewOf(const QString& id) const;

    QStringList order_;
    QString selectedId_;
    QHash<QString, MetricView> views_;
    MetricInputs inputs_;
    bool hasOutputSession_ = false;
    int mode_ = 0;

    PerformanceObjectList* list_ = nullptr;
    QScrollArea* listScroll_ = nullptr;
    PerformanceChart* chart_ = nullptr;
    SegmentedControl* modeControl_ = nullptr;
    QStackedWidget* modeStack_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* subtitleLabel_ = nullptr;
    QGridLayout* statsLayout_ = nullptr;
    QVector<QLabel*> statLabels_;
    QVector<QLabel*> statValues_;
    QVector<QLabel*> statSuffixes_;
    QWidget* detailHost_ = nullptr;
    QGridLayout* detailLayout_ = nullptr;
    QVector<QLabel*> detailLabels_;
    QVector<QLabel*> detailValues_;
    QLabel* overviewNote_ = nullptr;
    QLabel* detailNote_ = nullptr;
    QPushButton* upButton_ = nullptr;
    QPushButton* downButton_ = nullptr;
    QPushButton* topButton_ = nullptr;
    QPushButton* resetOrderButton_ = nullptr;
    QTimer* dragScrollTimer_ = nullptr;
};

} // 命名空间 labbeam::ui
