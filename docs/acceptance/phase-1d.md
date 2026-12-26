# 阶段 1D 验收记录 — Argus 风格多页工作台、性能页全部指标排序与日志/输出结果

日期：2026-12-27  
版本：`0.4.0-stage1d`（Qt 6.11.1 MinGW / FFmpeg 7.1.1 / MediaMTX v1.23.0 / QtMultimedia）  
环境：Windows x64、2560×1440、100% 缩放、交互式桌面；默认麦克风 `麦克风 (KZ Acoustics M2)`。  
本轮不改采集/音频/编码/封装管线，只重构界面、增加页面与数据层；阶段 1C 后端回归见 §6。

## 1. 用户要求与确认结果

用户提供两张 Argus（桌面系统监控软件）截图作为参考，要求：

1. 参考其信息架构重构界面：顶部页面标签、性能对象左侧列表 + 右侧大图、顶部指标带、底部状态栏。
2. 切换性能对象时，左侧选中高亮要有**滑动动画**。
3. 拆分项目整体内容，增加性能、日志、输出结果等页面。
4. 用户随后确认的调整：
   - 主页面（采集页）**只固定显示 4 张核心指标卡**：实测帧率、输出码率、抓屏耗时、丢帧；**去掉主页面自定义入口/弹层/右键隐藏/1–8 张选择**。
   - 性能页**显示全部指标**（目录 12 项；11 项有真实数据 + 队列深度“后续”占位），保留左侧列表 + 右侧大图 + 滑动高亮。
   - 自定义排序交互：**每项拖拽手柄（⋮⋮）+ 上移/下移/置顶按钮 + 恢复默认**，顺序持久化。
5. 复盘要求沿用：中文提交/注释/文档；真实数据不造假；干净预览图不含真实桌面；用户尚未手测的新交互单列。

页面集合（顶部标签）：**采集 / 性能 / 输出 / 日志 / 关于**（输出页标题“输出结果”）。  
窗口：默认 1320×900、最小 1120×760；保留**原生窗口框架**（未做 frameless）；保留 `--no-activate`、PrintWindow 自动化与 `--no-audio` 等 CLI 行为。

参考图由用户提供，仅用于布局/交互参考，未复制 Argus 品牌或截图进仓库；实现使用 LabBeam 自己的品牌、图标与浅色 Fluent 色系。

## 2. 实现概览

### 2.1 界面（新增/修改）

- 新增 `src/ui/` 18 个文件（9 对）：
  `apptabbar`（顶部标签 + 水平滑动下划线）、`segmentedcontrol`（通用分段控件，性能概览/详情、日志级别、输出筛选）、
  `capturepage`（采集页容器）、`performanceobjectlist`（12 项可排序左列表 + 垂直滑动高亮 + mini sparkline + 拖拽手柄 + 行内操作）、
  `performancechart`（60s 大图：网格/坐标/目标线/图例/空态）、`performancepage`（12 项内容、概览/详情、统计、口径说明）、
  `logspage`（真实日志尾随/筛选/搜索）、`outputspage`（真实输出会话列表/摘要/操作）、`aboutpage`。
- 删除 `src/ui/cardpicker.h/.cpp` 与 `metriccard` 的右键隐藏/卡片选择交互；主页面指标带固定 4 项。
- 修改 `mainwindow.h/.cpp`：页面壳（顶栏、全局 LIVE/IDLE、全局录制/推流胶囊、全局「停止输出」、五页 `QStackedWidget`、
  全局 InfoBar、页脚）；输出历史 begin/update/finish/save/load 与日志页接线；性能排序读写与日志。
- 修改 `src/ui/metrics.*`：删除旧卡片选择 API；新增 `coreCardIds()`、`defaultPerformanceOrder()`、
  `normalizePerformanceOrder()`、`loadPerformanceOrder()`、`savePerformanceOrder()`（`ui.ini` 的 `ui/performanceOrder`，
  旧 `ui/metricCards` 读取时清理）、`ChartKind::Empty`、输出时长 `elapsed` 序列；保留指标口径/EMA/60 点历史。
- 修改 `src/ui/icons.*` 与 `theme.cpp`：新增性能/日志/输出/复制/刷新/信息等自绘图标与页面样式。
- 新增数据层（见 2.2）；后端 `mediapipeline/audiocapture/screencapturer/headlessrunner` 未改。

### 2.2 数据层（新增，仅 QtCore）

- `src/logtail.h/.cpp`：解析 `capture.log` 的 `[时间] [级别] 消息` 格式（debug/info/warning/critical/fatal），
  `LogTailReader` 支持 `loadRecent(n)` 从文件末尾加载、`readNew()` 增量尾随、半行/UTF-8 截断处理、文件截断/替换重置、
  文件不存在不报错、错误写入 `*error`；无效前缀行按原文保留（`timestampValid=false`）。
- `src/outputhistory.h/.cpp`：`OutputSession`（类型、目标、UTC 起止时间、状态、时长、帧/包/负载/文件字节、丢帧、
  时间轴钳制、音频状态/帧/包、采集尺寸、fps、输出尺寸、错误）与 `OutputHistoryStore`（`begin/update/finish/find/clear`，
  容量 80、最新在前、JSON `{"version":1,"sessions":[...]}`、`QSaveFile` 原子写、损坏条目跳过并报错）。
  **Lead 修复点**：加载时把旧 `Recording` 改为 `Interrupted` 后自动写回（避免每次启动重复标记）；
  Windows 上自动写回前先关闭读取句柄；时间统一用 UTC；损坏 JSON 返回 false + 中文错误。
- `tests/test_state.cpp`：日志解析/尾随/半行/截断 + 输出历史 round-trip/容量/排序/异常中断/损坏 JSON/原子写。
  原 data-state 子 agent 在测试阶段失败后，由 Lead 接手修复测试与实现并跑通（`state_tests`）。

### 2.3 排序与动画

- 顶部页面标签：`AppTabBar` 自绘，`QPropertyAnimation` 驱动 `indicatorPos`，OutCubic，约 200ms；布局变化直接落位。
- 性能页左列表：`PerformanceObjectList` 自绘行（图标/标题/当前值/副标题/mini sparkline/拖拽手柄）；
  选中高亮圆角背景与左侧竖条随 `indicatorY` 用 `QPropertyAnimation`（OutCubic，约 240ms）垂直滑动；
  快速连续切换从当前动画位置继续；窗口 resize 直接落位。
- 排序：
  - 每行左侧拖拽手柄；拖拽时显示源行高亮与插入线，松手后按新顺序重排并触发高亮动画到新位置；选中项按 id 跟随。
  - 列表上方「上移 / 下移 / 置顶 / 恢复默认」按钮；`Alt+↑ / Alt+↓ / Alt+Home` 快捷键。
  - 每次变更写日志 `Performance order: ...`，并写 `ui.ini` 的 `ui/performanceOrder`；重启恢复；默认顺序=指标目录顺序。
  - 12 项列表可滚动；1320×900 下可见约 9 项，选中项保持可见。
- 性能页「概览 / 详情」用分段控件切换；详情为完整计数器表 + 口径说明；概览为大图 + 窗口统计 + 说明。
- 右侧 12 项内容：实测帧率/输出码率/抓屏耗时/丢帧/输出时长/已编码帧数/已抓帧数/抓屏失败/音频电平来自
  `MetricView`/`series` 与真实计数；采集分辨率=Aspect 占位；目标帧率=标尺；队列深度=“后续接入/暂不可用”空态。
- 统计标签与图表窗口一致：不足 60 秒时图为“最近 N 秒”，统计用“窗口平均/峰值/最低/最高”；停止后标“上次”。
- 拖拽边界（拖出视口自动滚动、拖拽松手落在自身等）与 Alt 快捷键未全部自动化（见 §8）。

## 3. 逐页验收

| 页面/功能 | 验证结果 |
|---|---|
| 壳/五页切换 | 采集、性能、输出、日志、关于切换正常；选中下划线水平滑动；全局 LIVE/IDLE 与录制/推流胶囊、全局「停止输出」；原生标题栏保留；默认 1320×900、最小 1120×760 实测可用（`docs/acceptance/phase-1d-min-*.png`）；`--no-activate`/PrintWindow 可用 |
| 采集页 | 固定 4 卡（实测帧率、输出码率、抓屏耗时、丢帧），无自定义按钮/弹层/右键；1C 采集/预览/本地录制/RTMP/区域选择/`--no-audio` 行为沿用；实时采集中约 29.9 fps、抓屏约 12 ms、丢帧 0（见性能/日志页截图） |
| 性能页：全部指标 | 12 项全部可选/可滚动：11 项真实数据 + 队列深度“后续”空态；每项右侧内容齐全；无数据/停止显示“—/上次”；不造 0；Mini sparkline 与右侧大图同步；`v2-perf-queue.png` 可见滚动到底部的音频/队列行 |
| 性能页：滑动动画 | 顶部标签下划线滑动、左列表高亮垂直滑动；`v2-anim-mid.png` 为高亮位于两项之间的中间帧，`v2-anim-end.png` 为落位；快速切换、布局变化不跳变 |
| 自定义排序 | 拖拽重排（合成鼠标，`capture,fps` → `fps,capture`，`v2-drag-result.png`）；按钮上移/下移/置顶/恢复默认；`Alt+↑/↓/Home`；排序后选中按 id 跟随；日志 `Performance order: ...`；重启顺序保留（`v2-order-restart.png`）；`ui.ini` 仅 `[ui] performanceOrder=...`；恢复默认回目录顺序 |
| 录制中切页 | 采集页开始本地录制 → 切到性能页，REC 00:04、输出时长/编码帧数/已抓帧数继续增长；顶栏「停止输出」结束会话（日志 `Local recording finished ... 12.75s/368 帧/file_bytes=4375771` + `Output session finished ... completed`），预览继续；切回采集页控制正常 |
| 日志页 | 用 `LogTailReader` 读取真实 `capture.log`；启动加载 400 行后约 400ms 尾随（截图到 565 条）；级别筛选（警告 4/565、信息筛选）、搜索（`RTMP` 9/567）、自动跟随、重新加载、打开文件/文件夹、清空视图（只清显示）已接线；续行/无效时间戳按原文显示；空文件/读取失败有空态；最多 2000 条 |
| 输出页 | 真实历史：本地 790 帧/26.86s/2,250,268 B；RTMP 395 帧/13.25s/fileBytes=0；新增本地 368 帧/12.75s/4,375,771 B；重启后仍全部显示（`phase-1d-outputs.png`）；进行中行实时刷新；摘要/筛选/打开文件/文件夹/复制路径已接线；文件不存在时经 InfoBar 提示，不删除文件；RTMP 不以文件大小判成功 |
| 关于页 | 版本 0.4.0、阶段 1D、自研/集成边界、Qt 6.11.1、avutil 59.39.100、MediaMTX v1.23.0、MinGW-w64、日志/ini/历史/录制目录、常用命令；可滚动 |
| InfoBar/错误 | 非法输入、管线启动失败、文件/目录不存在等内联 InfoBar 并写日志，不弹 QMessageBox、不抢焦点 |
| 旧功能 | `setRtmpAvailable`、`--no-audio` 初值、区域选择、录制/推流收尾逻辑保持；`--headless` 未受界面改动影响（见 §6） |

## 4. 单元测试与构建

Lead 最终构建（`capture-client/build`，Ninja Release）：

```text
CTest 3/3 通过：
  core_tests      队列/时间轴/共享 epoch/等待后丢弃
  ui_logic_tests  指标口径 + 核心卡固定 + 性能顺序归一化/持久化 + 音频状态
  state_tests     日志解析/尾随 + 输出历史 JSON/容量/异常中断/损坏容错
```

- 干净 PATH（不含 ffmpeg/其它工具）的 **MinGW Makefiles**（与 Qt Creator 同生成器）configure/build 通过，CTest 3/3 通过；验证后删除测试构建目录。当前 Qt Creator 的 Release 配置未在前台重建，但同源同 Kit 构建已验证；如未自动重新配置请点“构建 → 运行 CMake / Reconfigure”。
- 构建无 warning/error（子 agent 在 build-ui；Lead 在 build 与干净环境复核）。

## 5. 预览图与安全说明

安全候选均确认预览区为空态或自绘品牌画面，不含真实桌面内容；含真实桌面/调试的中间图已由子 agent 与 Lead 删除。交付文档图：

- `phase-1d-capture.png`：最终构建采集页，固定 4 卡、空态预览（**本轮没有拿到最终构建的干净“实时预览+指标”采集页图**：后半段受控品牌 viewer 被系统拒绝置顶；含桌面内容的中间图立即删除，未进入交付）。
- `phase-1d-performance.png`：实时采集中的性能页（12 项全部指标、mini sparkline、大图、窗口统计）。
- `phase-1d-performance-sort.png`：抓屏耗时已拖到顶部后的自定义顺序（拖拽手柄 + 上移/下移/置顶/恢复默认可见）。
- `phase-1d-performance-recording.png`：录制中切到性能页（全局 REC 00:04、停止输出、输出时长/编码/已抓帧实时变化、详情页）。
- `phase-1d-performance-queue.png`：滚动到底部的音频电平与队列深度空态（全部指标可见、不造数）。
- `phase-1d-logs.png`：真实日志页（尾随/筛选/搜索/跟随/打开/清空视图）。
- `phase-1d-outputs.png`：真实输出历史（两条本地 + 一条 RTMP，重启后保留）。
- `phase-1d-about.png`：关于页。
- `phase-1d-min-capture.png` / `phase-1d-min-performance.png`：最小 1120×760 布局。
- `phase-1d-performance-slide.gif`：**由切换前（`v2-idle-performance`）、动画中间帧（`v2-anim-mid`）、落位（`v2-anim-end`）三张真实截图合成**的滑动示意（非连续录屏）；中间帧可见高亮位于两项之间。

说明：预览图里的指标值来自真实采样/日志/ffprobe；品牌图源为静态画面，因此输出码率可能偏低（x264 对静态内容码率自然低），不是目标值失败。测试录制/历史会话已在交付前清理：`recordings/` 下测试 FLV 已删，`output-history.json`、`ui.ini` 已删除，首启为默认顺序/空历史；`capture.log` 保留为真实运行日志。最终包内不含 AppData 历史。

## 6. 回归与独立包验证（Lead）

### 6.1 最终构建 headless 回归（MediaMTX v1.23.0 运行于本机）

| 场景 | 结果 |
|---|---|
| 本地音视频 5 s（1000×700，30 fps，麦克风开） | exit 0；151 帧、388 包、728,604 B、5.055 s；H.264 + AAC 48 kHz stereo；视频/音频解码 exit 0；`audio_active=1`；raw/pkt/pcm 丢帧 0 |
| RTMP 8 s（`verify_1d`，640×480，30 fps） | exit 0；242 帧、620 包；推流中 API `room_verify_1d` ready=true、tracks=H264,MPEG-4 Audio；RTSP ffprobe = h264 + aac 48 kHz 2ch；停推后 API items=0 |
| MediaMTX | 用 `.tools/mediamtx-v1.23.0` + `deploy/mediamtx/mediamtx.yml`；验证后进程停止 |

### 6.2 打包（0.4.0-stage1d）

- 目录：`dist/LabBeamCapture-0.4.0-stage1d/`，约 **237,677,802 字节**（Qt Widgets/Multimedia 插件、5 个 FFmpeg DLL、MediaMTX v1.23.0、启动脚本、README；无 Go 运行时依赖）。
- zip：`dist/LabBeamCapture-0.4.0-stage1d.zip`，**99,863,825 字节**；SHA-256：`38420BA3B79B6C2C70E5516734C94FAFDEBB33F5ECA96AB8E17D8E9D730A19C4`。
- 包内 `LabBeamCapture.exe` SHA-256：`AB566560C36F4738348B00422C9F858E7DFA21C6A713EC886D02CC750E7EA3B5`。
- 包内 README 更新为阶段 1D（`README.txt` 11,191 字节）；启动脚本仍是 `启动LabBeam.cmd`、`启动MediaMTX.cmd`、`启动全套.cmd`、兼容 `启动采集预览.cmd` 与 `run-capture.cmd`。

**独立运行验证**（子进程 PATH 收窄为 `C:\Windows\System32;C:\Windows`，强制使用包内 Qt/FFmpeg 运行时；MediaMTX 使用包内 exe/config）：

| 场景 | 结果 |
|---|---|
| 包内 exe 本地音视频 4 s（1000×700，30 fps，音频开） | exit 0；122 帧、313 包、190 音频帧、1,092,437 B、4.074 s；H.264 + AAC 48 kHz stereo；音视频解码 exit 0；`audio_active=1`、丢帧 0 |
| 包内 exe RTMP 6 s（`pkg_verify_1d`，640×480，30 fps） | exit 0；183 帧、470 包、286 音频帧；API ready、tracks=H264,MPEG-4 Audio；RTSP h264 + aac 48 kHz 2ch；停推后 API items=0；丢帧 0 |
| MediaMTX（包内） | 启停正常；用完停止 |

未由 Lead 在最终包上用真实鼠标逐页点测 UI；页面/排序/日志/输出/关于的播放级验证由界面子 agent 在 `build-ui`（同源同 CMake 目标）完成，Lead 在最终源上复跑构建、CTest 3/3、干净环境构建与包内 headless/RTMP 验证。手测项见 §8。

## 7. 代码与提交

- 子 agent：UI 子 agent 先读参考图与现状、出方案后实现并自测；数据层子 agent 在测试阶段失败，Lead 接手修复并完成 `state_tests`。Lead 负责 CMake/版本 0.4.0、数据层修复、整体构建、回归、打包、文档与中文提交。
- 提交按功能拆分（中文消息）：数据层（日志尾随/输出历史/单测 + 版本）、界面基础组件与性能页、页面与主窗口壳、删除旧卡片选择、打包/README、文档/截图。旧 1B/1C 英文提交信息已在 1C 阶段改为中文；当前历史均为中文。
- 本轮新增源码注释/文档/用户可见文案均为中文；技术标识保留英文。`src/ui/cardpicker.*` 删除，旧 `ui/metricCards` 自动清理。

## 8. 已知问题与待你手测

1. **采集页最终实时截图缺失**：见 §5；功能未受影响，实时数据在性能/日志/输出页图中可见。若你需要采集页实时图，可在可置顶自绘源的环境重拍或临时遮挡采集区域。
2. 性能页 12 项在 1320×900 下需滚动（设计如此）；目标帧率标尺/分辨率占位已验证但未单独保留截图；队列深度为“后续”空态（后端未暴露队列长度，不估算）。
3. 拖拽自动滚动到视口外、拖拽松手落自身、Alt+↑/↓/Home 快捷键、拖拽中选中实时跟随的中间帧未逐一实测；拖拽（合成鼠标）、按钮置顶、恢复默认、重启顺序保留已实测。
4. 日志页“错误”筛选、不可读文件/目录、清空视图与打开文件/文件夹按钮仅代码接线+部分点击；输出页打开文件/文件夹/复制按钮未逐个点测；真实鼠标手感需你确认。
5. 最终包的 GUI 鼠标端到端未由 Lead 重跑（见 §6.2）；Qt Creator 前台未重建 1C/1D（命令行同 Kit/干净环境已验证）。
6. 1C 限制继续有效：全屏 30 fps 约 26.8–28.2 fps；RTMP 无自动重连/中途恢复；麦克风测试近乎静音，听感音画同步需有效人声；HLS/WHEP/边车/信令/观看页/延迟测量属于阶段 2–4；本地 FLV 的 VFR header 提示、目录写入限制、GamePP 覆盖层问题见前文。

**建议手测顺序**：
1. 新包 `启动全套.cmd` → 五页切换；主页面确认固定 4 卡且无自定义；性能页滚动看 12 项、点击切换看高亮动画；拖拽/按钮排序 → 重启看顺序保留 → 恢复默认。
2. 录制/推流中切页与顶栏「停止输出」；输出页看历史（重启后仍在）、打开文件夹/复制路径；日志页筛选/搜索/跟随/打开日志。
3. 仍需 1C 手测：本地音视频 + 有效人声、RTMP 图片/音画、错误 InfoBar、`--no-audio` GUI 录制、麦克风不可用降级。
4. Qt Creator Release 点运行（允许重新配置）；把问题发我。

## 9. 结论

阶段 1D 已按你确认的方案完成：Argus 风格五页工作台；采集页固定 4 卡、去掉自定义；性能页展示全部 12 项指标并支持拖拽手柄 + 上移/下移/置顶 + 恢复默认的持久化排序，选中高亮与顶部标签均有滑动动画；日志页读取真实 `capture.log`；输出页展示真实输出历史并持久化；关于页信息完整。数据层新增 `logtail`/`outputhistory` 与 `state_tests`，CTest 3/3；1C 后端回归、独立包与干净环境构建均通过。**请按 §8 手测确认后，再进入阶段 2（MediaMTX HLS/WHEP、Go 边车、观看页与延迟测量）。**
