#pragma once

#include <QWidget>

class QHBoxLayout;
class QVBoxLayout;

namespace labbeam::ui {

// 采集页容器：上方为可自选的指标卡带，下方为"预览舞台 + 右侧控制栏"。
// 具体的采集/录制/推流状态与槽仍由 MainWindow 持有并驱动，本页只负责
// 页面级布局（让壳里的页面切换与其他页面保持同一层级）。
class CapturePage : public QWidget {
public:
    explicit CapturePage(QWidget* parent = nullptr);

    void setMetricsBand(QWidget* band);
    void setWorkspace(QWidget* previewCard, QWidget* rail);

private:
    QVBoxLayout* root_ = nullptr;
    QVBoxLayout* bandLayout_ = nullptr;
    QHBoxLayout* workspace_ = nullptr;
};

} // 命名空间 labbeam::ui
