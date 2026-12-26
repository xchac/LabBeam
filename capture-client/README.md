# capture-client

C++17 + Qt 6 Widgets 采集推流端。**当前实现到阶段 1D：多页工作台（采集 / 性能 / 输出 / 日志 / 关于）+ 阶段 1C 的 GDI 采集、H.264/AAC、音视频交错、本地 FLV、RTMP 推流与 MediaMTX ingest 验收。**

阶段 2 才做 MediaMTX 观看端（HLS/WHEP）、转码边车与信令；当前没有自动重连、观看页或端到端延迟测量。

界面参考 Argus（用户提供的桌面监控软件截图）的信息架构，但使用 LabBeam 自己的品牌、自绘控件与浅色 Fluent 色系；保留原生窗口框架。默认窗口 1320×900、最小 1120×760。

- 预览图：[性能页（实时 12 项 + 大图）](../docs/acceptance/phase-1d-performance.png)、[采集页（固定 4 卡，安全空态）](../docs/acceptance/phase-1d-capture.png)、[自定义排序](../docs/acceptance/phase-1d-performance-sort.png)、[录制中性能页](../docs/acceptance/phase-1d-performance-recording.png)、[输出结果](../docs/acceptance/phase-1d-outputs.png)、[日志](../docs/acceptance/phase-1d-logs.png)、[关于](../docs/acceptance/phase-1d-about.png)、[滑动示意 GIF](../docs/acceptance/phase-1d-performance-slide.gif)。

## 阶段 1D：多页界面

| 页面 | 内容 |
|---|---|
| 采集 | **固定 4 张核心指标卡**：实测帧率、输出码率、抓屏耗时、丢帧（不再有自定义入口、弹层、右键隐藏或 1–8 张选择）；左预览舞台 + 右「画面 / 输出 / 控制」；阶段 1C 的采集、区域选择、帧率、麦克风开关/电平、本地 FLV / RTMP、开始/停止、错误 InfoBar 全部保留 |
| 性能 | 左侧**全部 12 项指标**（实测帧率、输出码率、抓屏耗时、丢帧、输出时长、已编码帧数、已抓帧数、抓屏失败、采集分辨率、目标帧率、音频电平、队列深度）；每行图标/标题/当前值/mini sparkline/拖拽手柄；选中高亮垂直滑动；右侧 60s 大图、概览/详情、窗口统计与口径说明；分辨率 Aspect 占位、目标帧率标尺、队列深度“后续/暂不可用”空态；无数据“—”，停止后“上次”；不造数 |
| 输出 | 真实本地 FLV / RTMP 会话历史；摘要、类型筛选、进行中实时刷新、打开文件/文件夹、复制路径/地址；历史写 `output-history.json`（最多 80 条）；重启保留；旧进行中会话重启后标“异常中断”；不删除输出文件；RTMP `fileBytes=0`，不以文件大小判成功 |
| 日志 | 读真实 `capture.log`；启动加载最近 400 行后约 400ms 尾随；级别筛选（全部/信息/警告/错误）、搜索、自动跟随、重新加载、打开日志文件/文件夹、清空视图（只清显示）；最多 2000 条；续行/无效时间戳按原文显示；空态/读取失败提示 |
| 关于 | 版本 0.4.0、阶段 1D、自研/集成边界、Qt/FFmpeg/MediaMTX 环境、日志/INI/历史/录制路径、常用命令 |

- **顶部/全局**：LabBeam 品牌、阶段徽标、全局 LIVE/IDLE、录制/推流胶囊、全局「停止输出」；页面标签下划线 `QPropertyAnimation` 水平滑动（约 200ms）；全局 InfoBar；底部状态栏（版本/目标帧率/输出规格/每 1 秒采样/日志路径）。录制/推流期间可切页，采集/预览继续；顶栏「停止输出」结束当前输出并写入历史。
- **性能页排序**：每行拖拽手柄（⋮⋮）；列表上方「上移 / 下移 / 置顶 / 恢复默认」；快捷键 `Alt+↑ / Alt+↓ / Alt+Home`；顺序持久化 `ui.ini` 的 `ui/performanceOrder`（默认=目录顺序；读取时清理旧 `ui/metricCards`）；每次变更写 `Performance order: ...` 日志；选中对象按 id 跟随；拖拽/切换时高亮用 `QPropertyAnimation`（OutCubic，约 240ms）垂直滑动；重启顺序保留。
- **UI 代码拆分**：`src/ui/` 下新增 `apptabbar`、`segmentedcontrol`、`capturepage`、`performanceobjectlist`、`performancechart`、`performancepage`、`logspage`、`outputspage`、`aboutpage`。`cardpicker.*` 已删除。`mainwindow` 保留状态机、槽、1 Hz 采样、录制/推流收尾与协调；页面只消费快照/数据层。
- **数据层**：`src/logtail.*`（日志解析/尾随）与 `src/outputhistory.*`（输出会话 JSON 持久化），仅依赖 QtCore；`tests/test_state.cpp` 覆盖日志解析/半行/截断与历史 round-trip/容量/异常中断/损坏容错。

## 阶段 1C 及之前功能（保留）

- **采集（1A）**：Win32 GDI `CreateDIBSection + BitBlt` 独立采集线程；主屏/区域；区域遮罩、Esc 取消；30/60/120 fps；`steady_clock` 节拍超时不补发；最新帧槽预览。
- **视频编码（1B）**：原始帧队列（8，丢最旧）→ sws_scale 等比缩放/黑边 1280×720 → libx264（Constrained Baseline、veryfast、zerolatency、B 帧 0、GOP 2s、目标 2500 kbps）→ 视频包队列（32，丢最旧）。
- **音频（1C）**：QtMultimedia `QAudioSource`（48 kHz/立体声/Int16）→ PCM 块队列（64，丢最旧）→ FFmpeg 原生 AAC 128 kbps → 音频包队列（32，等 20ms 仍满丢最旧）；`audioLevel` 为真实峰值；麦克风失败/不支持时降级仅视频并给出 `audioError`。
- **时间轴**：共享 A/V epoch（麦克风启动成功后建立）；视频 PTS=采样时间−epoch（1ms 基），音频 PTS=累计样本数（1/48000 基）；单调钳制计数；`--no-audio` 回退 1B 首帧 0。
- **封装/推流**：独占 `AVFormatContext` 的 mux 线程，`peek` + `av_compare_ts` 按 DTS 交错；本地 FLV 或 RTMP；停止时排空/冲刷 x264+AAC、写 trailer/关连接；无自动重连/退避。
- **headless**：`--headless --record` 本地、`--headless --rtmp` 推流；不创建窗口/不抢焦点；真实统计/错误/退出码。

## 运行

### 独立包（推荐先验证）

```text
dist\LabBeamCapture-0.4.0-stage1d\启动LabBeam.cmd        # 仅本地录制
dist\LabBeamCapture-0.4.0-stage1d\启动全套.cmd           # 先起 MediaMTX，再起 LabBeam（RTMP 用）
dist\LabBeamCapture-0.4.0-stage1d\启动MediaMTX.cmd       # 单独启动 MediaMTX
```

包内含 Qt Widgets/Multimedia 插件、MinGW、FFmpeg 7.1.1 运行时、MediaMTX v1.23.0。关闭 MediaMTX 日志窗口会停止服务器；1935/8554/8888/8889/9997 端口需空闲。默认本地输出在 `C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv`。RTMP 地址 `rtmp://127.0.0.1:1935/room_<房间>`；界面可填房间号（`[A-Za-z0-9_-]{1,32}`）或完整 `rtmp(s)://` URL。

AppData 下文件：`capture.log`（日志）、`ui.ini`（性能页顺序）、`output-history.json`（输出历史）、`recordings/`（本地录制）。交付前已清理测试录制/历史/INI，首启为空历史、默认顺序。

### Qt Creator（开发）

本机 Kit `Desktop Qt 6.11.1 MinGW 64-bit`，Release。1D 新增页面文件与数据层；下次构建通常自动重配，直接点运行即可；若未自动重配，点“构建 → 运行 CMake / Reconfigure”。**Lead 未在前台 Qt Creator 中重建 1D**；用命令行 Ninja 与干净 PATH 的 MinGW Makefiles 验证构建和 CTest 3/3。

- 性能看 Release；1A 实测 Debug 全屏 12.7 fps vs Release 29 fps。
- FFmpeg 查找：`-DFFMPEG_ROOT`/`FFMPEG_ROOT` → PATH 上 ffmpeg → Gyan WinGet 包；构建后把 5 个 FFmpeg DLL 复制到 exe 旁（避免加载 Qt 自带缺 libx264 的 avcodec）；QtMultimedia 也用同一套 Gyan FFmpeg。
- 本机配置：[CMakeLists.txt.user](.qtcreator/CMakeLists.txt.user)（git 忽略）；构建目录 `build/Desktop_Qt_6_11_1_MinGW_64_bit_*` 与命令行 `build/` 分开。

### 命令行构建/测试/打包

```powershell
pwsh -File scripts/build-capture.ps1 -Test   # Ninja Release + CTest 3/3
pwsh -File scripts/package-capture.ps1       # dist/LabBeamCapture-0.4.0-stage1d + zip
pwsh -File scripts/run-mediamtx.ps1          # MediaMTX（脚本会等到 MediaMTX 停止；自动化可改用包内 exe）
```

脚本参数：`-QtRoot`、`-MingwBin`、`-NinjaDir`、`-CMakeExe`、`-FfmpegRoot`；打包另有 `-MediaMtxRoot`。本机默认 Qt `C:\Qt\6.11.1\mingw_64`、FFmpeg 从 PATH/WinGet 自动发现。

## 命令行参数

```text
LabBeamCapture.exe [--fps 30|60|120] [--region x,y,w,h] [--no-autostart] [--no-audio]
                   [--record file.flv] [--no-activate]
                   [--headless (--record file.flv | --rtmp room|url) --duration 10]
```

| 参数 | 说明 |
|---|---|
| `--fps N` | 目标帧率 30/60/120，默认 30；非法回退 30 并记警告 |
| `--region x,y,w,h` | 主屏物理像素区域；越界裁剪，无效回退全屏 |
| `--no-autostart` | GUI 启动后不自动开始预览 |
| `--no-audio` | 仅视频；GUI 麦克风开关初值随之为关 |
| `--record file.flv` | GUI 预填本地输出路径；headless 本地输出（与 `--rtmp` 二选一） |
| `--rtmp room\|url` | headless RTMP 输出；房间号按默认服务器解析；GUI 用输出目标选择器 |
| `--headless` | 无窗口运行，不抢焦点 |
| `--duration N` | headless 时长 1–3600 秒，默认 10 |
| `--no-activate` | GUI 显示但不激活（后台自测） |
| `--version` / `--help` | Qt 标准信息（WIN32 无控制台时不可见） |

示例：

```powershell
LabBeamCapture.exe --headless --record F:\tmp\av.flv --duration 10 --region 0,0,1000,700 --fps 30
LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --fps 30
LabBeamCapture.exe --headless --record F:\tmp\video.flv --duration 4 --no-audio
LabBeamCapture.exe --headless --rtmp rtmp://127.0.0.1:1935/room_demo --duration 8 --fps 30
```

## 输出参数（初始值）

| 项 | 值 |
|---|---|
| 视频 | H.264 Constrained Baseline、1280×720、YUV420P、veryfast、zerolatency、B 帧 0、GOP 2s、目标 2500 kbps |
| 音频 | AAC LC、48 kHz、立体声、128 kbps；PCM Int16；格式不支持时降级仅视频 |
| 队列 | 视频原始帧 8（丢最旧）；视频包 32（丢最旧）；PCM 块 64（丢最旧）；AAC 包 32（等 20ms 再丢最旧） |
| 时间基 | 视频 1/1000；音频 1/48000；共享 epoch；B 帧关闭使 DTS=PTS |
| 容器/协议 | 本地 FLV 或 RTMP（FFmpeg libavformat）；停止/关闭先冲刷再写 trailer/关连接 |
| 性能页历史 | 1 Hz 采样，60 点窗口；窗口不足 60s 时标“最近 N 秒”；统计为“窗口平均/峰值/最低/最高” |
| 日志 | `capture.log`，Qt 格式；日志页最大显示 2000 条，读取最近 400 行后尾随 |
| 输出历史 | `output-history.json`，容量 80，UTC ISO 时间，QSaveFile 原子写 |

## 本机实测（2026-12-27，Release，非承诺值）

- 单测：CTest 3/3（`core_tests`、`ui_logic_tests`、`state_tests`）。
- Lead 最终构建 headless 回归：本地音视频 5 s（1000×700/30 fps）151 帧、388 包、728,604 B、5.055 s，H.264+AAC，解码 exit 0，丢帧 0；RTMP 8 s（`verify_1d`）242 帧、620 包，MediaMTX API ready、tracks=H264+MPEG-4 Audio，RTSP H.264+AAC，停推后 items=0。
- 独立包（最简 PATH）：本地 4 s 122 帧/313 包/1,092,437 B/4.074 s；RTMP 6 s 183 帧/470 包/API ready/RTSP H.264+AAC/停推 items=0。
- 1C 历史：本地 10 s 302 帧+473 AAC 包/1,684,116 B/10.090 s；RTMP 12 s 361 帧/927 包；仅视频 4 s 121 帧/271,648 B。
- 1D 界面：性能页 12 项全部可滚动/内容齐全；拖拽（合成鼠标）交换、上移/下移/置顶/恢复默认、重启顺序保留；录制中切页继续、全局停止输出结束（12.75s/368 帧/4,375,771 B）；历史含本地 790 帧/26.86s/2,250,268 B 与 RTMP 395 帧/13.25s/fileBytes=0，重启保留；日志尾随（截图 565 条）、警告 4/565、搜索 RTMP 9/567；最小 1120×760 可用。
- 完整命令、日志摘录、SHA-256 与未验证项：[docs/acceptance/phase-1d.md](../docs/acceptance/phase-1d.md)。

## 代码结构

| 文件 | 职责 |
|---|---|
| `src/main.cpp` | QApplication、日志、命令行解析、headless/GUI 分流 |
| `src/mainwindow.{h,cpp}` | 多页壳、采集/录制/推流状态机、指标采样、全局状态/停止输出、输出历史接线、排序配置 |
| `src/ui/apptabbar.*` | 顶部页面标签 + 水平滑动下划线 |
| `src/ui/capturepage.*` | 采集页容器（固定 4 卡带 + 预览/右栏） |
| `src/ui/performanceobjectlist.*` | 12 项可排序左列表 + 垂直滑动高亮 + 拖拽/按钮/快捷键 + mini sparkline |
| `src/ui/performancechart.*` / `performancepage.*` | 60s 大图与性能页 12 项内容/概览/详情 |
| `src/ui/logspage.*` | 日志页（LogTailReader、筛选、搜索、跟随、打开） |
| `src/ui/outputspage.*` | 输出页（OutputHistoryStore、摘要、筛选、操作） |
| `src/ui/aboutpage.*` | 关于/环境/路径/命令 |
| `src/ui/{metriccard,sparkline,segmentedcontrol,statuspill,infobar,toggleswitch,levelmeter,fluentcombobox,elidedlabel,icons,theme,metrics}.*` | 指标卡、火花线、分段、胶囊、InfoBar、开关、电平、下拉、省略标签、图标、主题、指标目录/追踪/排序持久化 |
| `src/logtail.{h,cpp}` | 日志解析与尾随（loadRecent/readNew、半行、截断、级别） |
| `src/outputhistory.{h,cpp}` | 输出会话模型与 JSON 持久化（容量 80、异常中断恢复、原子写） |
| `src/previewwidget.*` / `regionselector.*` | 预览舞台 / 主屏选区 |
| `src/screencapturer.*` / `latestframeslot.h` / `framehub.h` | GDI 采集线程 / 最新帧槽 / 管线挂接 |
| `src/boundedqueue.h` / `timelineclock.h` / `capturetypes.h` | 有界队列 / 实时时间轴 / 统计与帧类型 |
| `src/audiocapture.*` / `mediapipeline.*` | 麦克风采集 / H.264+AAC+音视频交错+本地/RTMP+冲刷 |
| `src/headlessrunner.*` | 无窗口本地/RTMP 验收 |
| `src/logging.*` | Qt 消息处理器：追加日志文件 + 转发 |
| `tests/test_core.cpp` / `test_metrics.cpp` / `test_state.cpp` | 队列/PTS；指标与排序；日志与输出历史 |

### 设计要点

- 生产者不阻塞；视频队列立即丢最旧，音频包先等 20ms 仍满再丢最旧；mux 线程独占 `AVFormatContext`；停止顺序：停输入→停麦克风/关 PCM→编码器冲刷→关包队列→mux 写 trailer/关连接→join。
- 共享 epoch 在 `QAudioSource::start()` 成功之后建立；1C 实测视频首 PTS≈0.023 s、音频 0.0 s。
- 性能页只消费 `MetricsTracker` 的快照/序列与真实计数，不自行采样；1 Hz 采样复用现有状态定时器；无数据不造 0；队列深度无后端字段时为空态。
- 排序只改变展示顺序：`normalizePerformanceOrder` 丢弃未知/重复、缺失按目录顺序补齐；`ui.ini` 读写失败不阻塞界面；选中按 id 跟随；持久化键 `ui/performanceOrder`。
- 输出历史：管线启动成功后 `begin`，状态刷新时 `update`，停止/失败后补 `fileBytes/endedAt/error` 并 `finish`；`begin/finish` 后各 `save` 一次；本地文件大小用最终 `QFileInfo`，RTMP 不用文件大小。
- 日志页只读文件：半行/UTF-8 截断留待下次；文件不存在不报错；截断/替换重置偏移；不修改/删除日志文件。
- 错误：FFmpeg 打开/写头/编码/写包/关闭失败都有错误文本与 failed 状态；GUI 转 InfoBar + 日志，headless 非零退出。
- 本机环境注意：Qt 自带缺 libx264 的 avcodec、目录写入限制、QSettings 注册表 AccessError、GamePP 注入，处理方式见根 README 与验收文档。

## 已知限制

- 麦克风测试时输入近乎静音：AAC 轨/时间戳成立，但听感唇音同步需用可听人声复测；界面显示真实低电平。
- 采集页最终构建的“实时预览+指标”干净截图未取得（受控品牌源置顶被拒）；交付用安全空态图；实时指标见性能/日志/输出页截图。
- 性能页 12 项在 1320×900 下需滚动（设计如此）；队列深度为空态“后续”；拖拽自动滚动到视口外、拖拽松手落自身、Alt 快捷键未逐一自动化；日志“错误”筛选/不可读文件/清空视图/打开按钮、输出页打开/复制按钮未全部逐项手测。
- 最终包 GUI 鼠标逐页点测未由 Lead 重跑；Qt Creator 前台未重建 1D；干净环境构建/CTest 与包内 headless/RTMP 已验证。
- RTMP 无自动重连/退避/重送序列头；MediaMTX 中途重启/网络断未测；音频固定 48k/2ch/Int16、不处理热插拔；队列实测未满（策略由单测覆盖）；全屏 30 fps 约 26.8–28.2 fps；60 fps 目标 53.89 fps；120 fps 未复测。
- HLS/WHEP/边车/信令/观看页/延迟测量属于阶段 2–4；当前界面推流成功不等于观看端已验收。
- 本地 FLV 的 VFR header 提示、GamePP、目录写入、QSettings 问题见根 README；未做单实例限制。
- 旧 1C 界面截图与“卡片自选”属于历史，已在 1D 取消并由性能页排序取代。

## 下一步（阶段 2）

1. 验证原路径 `room_<id>` 的 HLS/WHEP 行为（MediaMTX 已能 RTMP ingest/RTSP 回读）。
2. 写 Go 边车：轮询 `/v3/paths/list`，FFmpeg RTSP 拉流、`-c:v copy`、AAC→Opus，RTSP 发布 `webrtc_<id>`；重试/退出/日志。
3. 静态观看页（WHEP 优先、HLS 回退）；实测端到端延迟并写验收。
4. 之后阶段 3 信令、阶段 4 Compose 与定稿。
