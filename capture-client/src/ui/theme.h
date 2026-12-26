#pragma once

#include "metrics.h"

#include <QColor>
#include <QFont>
#include <QString>

namespace labbeam::ui {

namespace color {
extern const QColor Page;
extern const QColor Surface;
extern const QColor SurfaceMuted;
extern const QColor Border;
extern const QColor BorderStrong;
extern const QColor BorderFocus;
extern const QColor Text;
extern const QColor Text2;
extern const QColor Text3;
extern const QColor Text4;
extern const QColor Accent;
extern const QColor AccentHover;
extern const QColor AccentPressed;
extern const QColor AccentSoft;
extern const QColor AccentInk;
extern const QColor Success;
extern const QColor SuccessSoft;
extern const QColor SuccessInk;
extern const QColor Warning;
extern const QColor WarningSoft;
extern const QColor WarningInk;
extern const QColor Danger;
extern const QColor DangerSoft;
extern const QColor DangerInk;
extern const QColor StageTop;
extern const QColor StageBottom;
extern const QColor Guide;
} // 命名空间 color

// UI 文本：Microsoft YaHei UI（拉丁字符回退到 Segoe UI）。数字文本：
// Segoe UI Variable Display -> Segoe UI，并在字体支持 "tnum" 特性时
// 启用等宽数字。
QFont uiFont(int pixelSize, int weight = 400, bool numeric = false);

// 指标色相（hue）对应的强调色/色点/曲线颜色。
QColor hueColor(MetricHue hue);

// 标准控件与标签角色的全局样式表。自绘控件（卡片、胶囊、开关、
// 弹层）直接使用 token 绘制。
QString appStyleSheet();

} // 命名空间 labbeam::ui
