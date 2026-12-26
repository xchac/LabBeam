#pragma once

#include "outputhistory.h"

#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace labbeam::ui {

class ElidedLabel;
class SegmentedControl;

// 输出页：展示 OutputHistoryStore 中的真实输出会话（本地 FLV / RTMP 推流），
// 包含摘要统计、类型筛选、进行中行实时更新、打开文件/文件夹与复制路径。
// 页面只读取 store，不修改/删除任何输出文件；数据写入由 MainWindow 负责。
class OutputsPage : public QWidget {
    Q_OBJECT

public:
    explicit OutputsPage(QWidget* parent = nullptr);

    void setStore(OutputHistoryStore* store);
    void refresh();

signals:
    void errorOccurred(const QString& title, const QString& message);
    void statusMessage(const QString& message);

private:
    void buildUi();
    void rebuildRows();
    void updateSummary();
    void openSessionFile(const OutputSession& session);
    void openSessionFolder(const OutputSession& session);
    void copyTarget(const OutputSession& session);
    void showNotice(const QString& text);
    void clearNotice();

    OutputHistoryStore* store_ = nullptr;
    int filter_ = 0;

    ElidedLabel* subtitleLabel_ = nullptr;
    ElidedLabel* countLabel_ = nullptr;
    QLabel* noticeLabel_ = nullptr;
    SegmentedControl* filterControl_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QWidget* listHost_ = nullptr;
    QVBoxLayout* listLayout_ = nullptr;
    QVector<QLabel*> summaryValues_;
    QVector<QLabel*> summarySuffixes_;
};

} // 命名空间 labbeam::ui
