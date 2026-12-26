#pragma once

#include "capturetypes.h"

#include <QString>

namespace labbeam {

struct HeadlessOptions {
    QRect region;
    int fps = 30;
    int durationSeconds = 10;
    QString outputUrl; // 本地 .flv 路径或 rtmp(s):// URL
    int outputWidth = 1280;
    int outputHeight = 720;
    int bitrateKbps = 2500;
    bool audioEnabled = true;
};

// 在不创建任何窗口的情况下运行 屏幕采集 -> H.264 -> FLV 流程。
// 用于后台/自动化验收，不能抢占桌面焦点。
// 成功返回 0，配置或运行时失败返回非 0。
int runHeadless(const HeadlessOptions& options);

} // namespace labbeam
