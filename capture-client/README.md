# capture-client

C++17 + Qt 6 Widgets 采集推流端。**当前实现到阶段 1C：GDI 采集 + 预览 + H.264/AAC + 音视频按 DTS 交错 + 本地 FLV / RTMP 推流 + MediaMTX ingest 验收 + 现代可自选指标界面；含独立打包、Qt Creator 工程与 headless 验收入口。**

阶段 2 才做 MediaMTX 观看端（HLS/WHEP）、转码边车与信令；当前没有自动重连、观看页或端到端延迟测量。

界面：顶部火花线指标带（默认 4 张，可自选 1–8 张并持久化）+ 左侧预览舞台 + 右侧画面/输出/控制栏；支持本地 FLV / RTMP 互斥输出、麦克风开关与电平、内联错误 InfoBar。见 [RTMP 推流中](../docs/acceptance/phase-1c-ui.png)、[本地录制中](../docs/acceptance/phase-1c-record.png)、[6 卡布局](../docs/acceptance/phase-1c-cards.png)。

## 已实现功能

- **采集（1A）**：Win32 GDI `CreateDIBSection + BitBlt`，独立采集线程；主屏全屏或物理像素区域；区域遮罩、Esc 取消、`--region`；目标帧率 30/60/120 fps；`steady_clock` 节拍超时不补发；最新帧槽预览。
- **视频编码（1B）**：原始帧队列（8，丢最旧）→ `libswscale` 等比缩放/黑边到 1280×720 → `libx264`（Constrained Baseline、veryfast、zerolatency、B 帧 0、GOP 2 s、目标 2500 kbps）→ 视频包队列（32，丢最旧）。
- **音频（1C）**：QtMultimedia `QAudioSource` callback 采默认麦克风，48 kHz/立体声/Int16；PCM 块队列（64，丢最旧）→ 音频编码线程 → FFmpeg 原生 AAC 128 kbps → 音频包队列（32，先等 20 ms，仍满丢最旧）；`audioLevel` 为真实峰值。设备/启动失败自动降级为仅视频并给出 `audioError`。
- **时间轴（1B/1C）**：视频 PTS = 采样时刻 − 共享 epoch（1 ms 基）；音频 PTS = 累计样本数（1/48000 基）；共享 epoch 在麦克风启动成功后才建立（修复设备打开约 0.3 s 导致的音画偏移）。重复/回退钳制 +1 ms 并计数；音频禁用时视频回退首帧 PTS=0。
- **封装/推流（1B/1C）**：封装线程独占 `AVFormatContext`；`peek` 视频/音频包队列，`av_compare_ts` 选较小 DTS 后写包；用 `av_packet_rescale_ts` 对齐流时间基；目标为本地 `.flv` 或 `rtmp(s)://`。停止时排空/冲刷 x264 与 AAC、写 trailer、关连接。**无自动重连/退避/中途恢复。**
- **界面（1C）**：见下。
- **headless 验收**：无窗口、不抢焦点；`--headless --record ...` 本地模式校验文件、`--headless --rtmp ...` 推流模式校验错误/帧/包（不伪造本地文件大小）；每秒日志含采集/编码/音频/丢帧/字节统计。
- **测试**：`core_tests`（队列/时间轴/等待后丢弃/peek）+ `ui_logic_tests`（指标口径/EMA/60 点/持久化/音频状态），CTest 2/2。

## 界面（阶段 1C）

- 顶栏：品牌 + “采集控制台” + 阶段徽标 + 「自定义」。
- 指标带：12 个候选指标；默认 4 张 = 实测帧率（最近 1 s 平滑，平均在副标题）、输出码率（写出负载字节增量，不含容器开销）、抓屏耗时、丢帧（raw+pkt+pcm）；5–8 张自动两行；所有候选持续 1 Hz 采样，新加卡片立即有历史。
- 卡片自选：整行可点；1–8 张限制；恢复默认；右键隐藏；持久化写 `ui.ini`（`QSettings(IniFormat)`，与 `capture.log` 同目录；本机代理会话原生注册表写入 AccessError），键 `ui/metricCards`。
- 预览：深色舞台、LIVE/IDLE、REC/推流计时、来源/分辨率/帧率 chips、空态；预览图上不再叠分辨率角标。
- 右侧：画面（主屏/选定区域、框选、帧率）、输出（本地 FLV / RTMP 分段、路径或房间号/URL + 解析地址、麦克风开关 + 状态 + 6 格真实电平）、控制（开始/停止预览、开始/停止录制或推流、状态）。输出中禁用目标/路径/麦克风开关。
- 错误：顶部内联 InfoBar（不弹 QMessageBox、不抢焦点；同时写日志与状态行）。成功启动后清除。
- 属性：默认 1180×960、最小 1040×800（右栏上部滚动、控制固定底部）；启动按屏幕可用区夹取；保留原 objectName 与状态机流程。
- 代码在 `src/ui/`：`theme`（token/QSS）、`icons`、`metrics`（目录/追踪器/持久化）、`sparkline`、`metriccard`、`cardpicker`、`statuspill`、`infobar`、`toggleswitch`、`levelmeter`、`fluentcombobox`、`elidedlabel`；界面设计由独立子 agent 先做只读提案，Lead 审阅后实现/集成。

## 运行

### 独立包（推荐先验证）

```text
dist\LabBeamCapture-0.3.0-stage1c\启动LabBeam.cmd        # 仅本地录制
dist\LabBeamCapture-0.3.0-stage1c\启动全套.cmd           # 先起 MediaMTX，再起 LabBeam（RTMP 用）
dist\LabBeamCapture-0.3.0-stage1c\启动MediaMTX.cmd       # 单独启动 MediaMTX
```

包内含 Qt Widgets/Multimedia 插件、MinGW、FFmpeg 7.1.1 运行时、MediaMTX v1.23.0。关闭 MediaMTX 日志窗口会停止服务器；1935/8554/8888/8889/9997 端口需空闲。默认本地输出在 `C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv`。

RTMP 地址：`rtmp://127.0.0.1:1935/room_<房间>`；界面可填房间号（`[A-Za-z0-9_-]{1,32}`）或完整 `rtmp(s)://` URL。`启动全套.cmd` 会在 2 秒后启动采集端。

### Qt Creator（开发）

本机已配置 Kit `Desktop Qt 6.11.1 MinGW 64-bit`，当前 Release。1C 改了 CMake、加入 QtMultimedia 与 `src/ui/` 文件；下次构建通常会自动重新配置，直接点运行即可；若未自动重配，点“构建 → 运行 CMake”/Reconfigure。**Lead 未在前台 Qt Creator 中重建 1C**，使用命令行 Ninja 与干净环境 MinGW Makefiles 验证构建（见 [phase-1c.md](../docs/acceptance/phase-1c.md)）。

- 性能看 Release：1A 实测 Debug 全屏 12.7 fps vs Release 29 fps。
- 首次配置：打开 `CMakeLists.txt` → 选 Kit → Configure Project → 切 Release → 运行。
- FFmpeg 查找：`-DFFMPEG_ROOT`/`FFMPEG_ROOT` → PATH 上 ffmpeg → Gyan WinGet 包；构建后把 5 个 FFmpeg DLL 复制到 exe 旁（避免加载 Qt 自带缺 libx264 的 avcodec）。QtMultimedia 运行时使用同一套 Gyan FFmpeg。
- 本机配置：[CMakeLists.txt.user](.qtcreator/CMakeLists.txt.user)（git 忽略）；Qt Creator 构建目录 `build/Desktop_Qt_6_11_1_MinGW_64_bit_*` 与命令行 Ninja 的 `build/` 分开。

### 命令行构建/测试/打包

```powershell
pwsh -File scripts/build-capture.ps1 -Test   # Ninja Release + CTest
pwsh -File scripts/package-capture.ps1       # dist/LabBeamCapture-0.3.0-stage1c + zip
pwsh -File scripts/run-mediamtx.ps1          # MediaMTX（需 .tools/mediamtx-v1.23.0）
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
| `--no-audio` | 仅视频（关闭麦克风）；GUI 中麦克风开关初值也随之为关 |
| `--record file.flv` | GUI 预填本地输出路径；headless 本地输出（与 `--rtmp` 二选一） |
| `--rtmp room\|url` | headless RTMP 输出；房间号按默认服务器解析；GUI 里目前用输出目标选择器（此参数只接 headless） |
| `--headless` | 无窗口运行；不创建窗口/不抢焦点 |
| `--duration N` | headless 时长 1–3600 秒，默认 10 |
| `--no-activate` | GUI 显示但不激活（后台自测） |
| `--version` / `--help` | Qt 标准信息（WIN32 无控制台时不可见） |

示例：

```powershell
# 本地音视频 10 s
LabBeamCapture.exe --headless --record F:\tmp\av.flv --duration 10 --region 0,0,1000,700 --fps 30
# RTMP 12 s（MediaMTX 需已运行）
LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --fps 30
# 仅视频 4 s
LabBeamCapture.exe --headless --record F:\tmp\video.flv --duration 4 --no-audio
# 完整 URL 也可
LabBeamCapture.exe --headless --rtmp rtmp://127.0.0.1:1935/room_demo --duration 8 --fps 30
```

## 编码/输出参数（初始值）

| 项 | 值 |
|---|---|
| 视频 | H.264 Constrained Baseline、1280×720、YUV420P、veryfast、zerolatency、B 帧 0、GOP 2 s、目标 2500 kbps |
| 音频 | AAC LC、48 kHz、立体声、128 kbps；QtMultimedia 采 Int16 PCM；不支持 48k/2ch/Int16 时降级仅视频 |
| 队列 | 视频原始帧 8（丢最旧）；视频包 32（丢最旧）；PCM 块 64（丢最旧）；AAC 包 32（等 20 ms 再丢最旧） |
| 时间基 | 视频 1/1000；音频 1/48000；共享 epoch；B 帧关闭使 DTS=PTS |
| 容器/协议 | 本地 FLV 或 RTMP（同一 FLV muxer/RTMP 协议，由 FFmpeg libavformat 提供） |
| 本地输出 | H.264 + AAC（若麦克风可用）；VFR；停止/关闭先冲刷再写 trailer |
| RTMP 输出 | 同内容推到 `room_<id>`；停止后 MediaMTX 路径下线；连接失败在 start 报错、无自动重连 |

## 日志

```text
C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log
```

示例（真实测试）：

```text
Audio pipeline active: device='麦克风 (KZ Acoustics M2)' 48000 Hz stereo Int16 -> AAC 128 kbps, shared A/V epoch set after capture start
Headless session finished: ok=1 mode=local-flv output=... file_bytes=1684116 capture_frames=302 encoded_frames=302 packets_written=775 raw_dropped=0 packet_dropped=0 audio_active=1 audio_frames=472 audio_packets=473 audio_pcm_dropped=0 timeline_clamps=0 elapsed=10.33s avg_capture_ms=9.35 error=none audio_error=none
```

RTMP 失败示例：

```text
[critical] Failed to start video pipeline: RTMP connect/publish failed for rtmp://127.0.0.1:19399/room_offline: ... (check that MediaMTX is running and listening on the RTMP port)
```

界面错误同时写入日志（`UI error: ...`）；错误不再弹窗。

## 本机实测（2026-12-27，Release，非承诺值）

- 本地音视频 10 s（1000×700/30 fps）：302 视频帧 + 473 AAC 包、1,684,116 B、10.090 s；PTS 单调；视频/音频解码 exit 0；麦克风近乎静音（mean≈-75 dB）。
- RTMP 12 s（room_labbeam_test）：361 帧、566 音频包、927 包写出、丢帧 0；MediaMTX path ready、tracks=H264+MPEG-4 Audio；RTSP 读出 H.264+AAC；停推后下线。
- RTMP 失败端口：约 5 s 报错、exit 1；`--record`+`--rtmp` 同时给 exit 2。
- 仅视频 4 s：121 帧/121 包、271,648 B、4.008 s。
- 界面：本地录制约 57 s（1710 帧、4382 包、5,385,703 B、57.0 s，音视频解码通过；品牌图源）；RTMP 约 15.5 s（455 帧、1169 包、API ready、停推下线）；卡片自选/持久化、InfoBar、`--no-audio` 初值、8 卡/最小尺寸关键冒烟见验收文档。
- 1B 数据（保留）：区域 1000×700/30 fps/12 s → 29.98 fps；全屏 30 fps → 26.77 fps；60 fps 目标 → 53.89 fps。
- CTest 2/2；Go 1.27.5、MediaMTX v1.23.0 官方校验通过。

完整记录、命令与未验证项：[docs/acceptance/phase-1c.md](../docs/acceptance/phase-1c.md)。

## 代码结构

| 文件 | 职责 |
|---|---|
| `src/main.cpp` | QApplication、日志、命令行解析、headless/GUI 分流 |
| `src/mainwindow.{h,cpp}` | 新界面布局、预览/录制/推流状态机、指标采样、卡片自选/持久化、InfoBar、1C 控件 |
| `src/previewwidget.{h,cpp}` | 深色舞台、空态、最新帧绘制 |
| `src/regionselector.{h,cpp}` | 主屏选区遮罩（1C 仅配色/圆角调整） |
| `src/screencapturer.{h,cpp}` | GDI 采集线程、节拍、采样时间戳、计数、错误 |
| `src/latestframeslot.h` | 线程安全单槽最新帧（预览） |
| `src/boundedqueue.h` | 有界队列：丢最旧、等待后丢最旧、peek、close 排空、计数 |
| `src/timelineclock.h` | 真实时间轴/共享 epoch PTS 与单调钳制 |
| `src/audiocapture.{h,cpp}` | QtMultimedia 麦克风采集（48 kHz/2ch/Int16） |
| `src/mediapipeline.{h,cpp}` | H.264 + AAC、音视频队列/线程、按 DTS 交错、本地 FLV/RTMP、统计/错误/冲刷 |
| `src/framehub.h` | 采集回调与输出管线之间的线程安全挂接 |
| `src/headlessrunner.{h,cpp}` | 无窗口录制/推流验收（本地/RTMP，事件泵，退出码） |
| `src/ui/*` | 主题/图标/指标目录/追踪器/火花线/指标卡/弹层/徽标/InfoBar/开关/电平/下拉/省略标签 |
| `src/logging.{h,cpp}` | Qt 消息处理器：文件追加 + 镜像原 handler/stderr |
| `tests/test_core.cpp` | 队列/时间轴/共享 epoch 单测 |
| `tests/test_metrics.cpp` | 指标口径/历史/持久化/音频状态单测（QtCore） |

### 设计要点

- 生产者不阻塞：采集线程只投递预览与原始帧队列；音频 Qt 回调只拷贝 PCM 入队；编码线程等待/丢弃策略不同——视频立即丢最旧，音频包先等 20 ms，仍满丢最旧。
- 封装线程独占 `AVFormatContext`；先 `peek` 两队列再按 DTS 取包，避免多线程并发写 muxer 与乱序；停止顺序：停输入 → 停麦克风/关 PCM → 音频/视频编码线程冲刷 → 关包队列 → mux 写 trailer/关连接 → join。
- 共享 epoch 放在 `QAudioSource::start()` 成功之后：设备打开约 0.3 s，若先设 epoch，音频会早于视频 0.3 s；1C 实测已修正为视频首 PTS≈0.023 s、音频 0.0 s。
- VFR：采样时间戳给出真实缺口；`ffprobe` 的 `r_frame_rate/avg_frame_rate` 是估值；对 VFR 文件用 rawvideo/s16le 做纯解码校验。
- UI 线程只做展示与 1 Hz 采样（复用 200 ms `statsTimer_`，不新增线程/定时器）；曲线 60 点、只重绘卡片；卡片选择即时写 INI。
- 错误：FFmpeg 打开/写头/编码/写包/关闭失败都有错误文本与 failed 状态；GUI 转 InfoBar + 日志，headless 非零退出。RTMP 中途断流/自动重连未实现。
- 本机环境注意：Qt 自带缺 libx264 的 avcodec、目录写入限制、QSettings 注册表 AccessError、GamePP 注入，处理方式见根 README 与验收文档。

## 已知限制

- 麦克风测试时输入近乎静音：AAC 轨/时间戳成立，但听感唇音同步需你用可听人声复测；界面显示真实低电平。
- 全屏 30 fps 加编码仍约 26.8–28.2 fps；区域 1000×700 可达 ~30 fps；60 fps 目标 53.89 fps；120 fps 未在编码路径复测。
- RTMP 无自动重连/退避/重送序列头；MediaMTX 中途重启、网络断、半开连接未测。
- 音频固定 48k/2ch/Int16，不重采样、不处理热插拔；麦克风失败自动降级。
- 队列实测未满；满队列策略由单测覆盖，未做人为拥塞注入。
- HLS/WHEP/边车/信令/观看页/延迟测量属于阶段 2–4；当前界面推流成功不等于观看端已验收。
- 弹层点击外部关闭、InfoBar ×、右键隐藏等鼠标交互未自动化；真实硬件麦克风不可用降级未强制触发；`--no-audio` GUI 录制未单独跑。
- 未在前台 Qt Creator 重建 1C（命令行/干净环境验证）；旧包保留在 dist。

## 下一步（阶段 2）

1. 验证原路径 `room_<id>` 的 HLS/WHEP 行为（MediaMTX 已能 RTMP ingest/RTSP 回读）。
2. 写 Go 边车：轮询 `/v3/paths/list`，FFmpeg RTSP 拉流、`-c:v copy`、AAC→Opus，RTSP 发布 `webrtc_<id>`；重试/退出/日志。
3. 静态观看页（WHEP 优先、HLS 回退）；实测端到端延迟并写验收。
4. 之后阶段 3 信令、阶段 4 Compose 与定稿。
