# 阶段 1C 验收记录 — 麦克风 AAC、音视频交错、RTMP/MediaMTX 与现代可自选界面

> **后续说明（阶段 1D）**：界面已在 1D 按用户提供的 Argus 参考重构为多页工作台（采集/性能/输出/日志/关于）；主页面固定 4 张核心卡、**取消 1C 的卡片自选/隐藏**，自定义排序改在性能页；日志页/输出历史页为 1D 新增。1C 的后端（麦克风 AAC、音视频交错、本地 FLV、RTMP、MediaMTX ingest）保持不变。本文件保留 1C 时点的界面、截图与实测记录作为历史；当前界面、数据层与打包见 [phase-1d.md](phase-1d.md)。

日期：2026-12-27  
版本：`0.3.0-stage1c`（Qt 6.11.1 MinGW / FFmpeg 7.1.1 / QtMultimedia / MediaMTX v1.23.0）  
环境：Windows x64（Ryzen 5 5600 / 2560×1440 / 100% 缩放），交互式桌面，默认麦克风 `麦克风 (KZ Acoustics M2)`；Go 1.27.5 与 MediaMTX v1.23.0 安装在 `.tools/`（git 忽略）。  
原始测试 FLV 与含真实桌面内容的调试图已删除；本文只保留数值、命令与日志摘录。截图使用的采集源是自绘品牌画面（非真实桌面）。

## 1. 目标、完成范围与明确未做

| 目标 | 结果 |
|---|---|
| 麦克风采集 | 完成；QtMultimedia `QAudioSource` callback 模式，默认输入，协商 48 kHz / 立体声 / Int16 |
| AAC 编码 | 完成；FFmpeg 原生 AAC 128 kbps，48 kHz/立体声，`AV_CODEC_FLAG_GLOBAL_HEADER` |
| 音频/视频时间轴 | 完成；共享 A/V epoch（放在麦克风启动成功后），视频 1 ms、音频 1/48000 时间基；PTS/DTS 单调 |
| 音视频按 DTS 交错 | 完成；封装线程 `peek` 双包队列 + `av_compare_ts`，较小 DTS 先写 |
| 本地音视频 FLV | 完成；停止时冲刷 x264/AAC、写 trailer；`--no-audio` 仅视频路径保留 |
| RTMP 推流 | 完成；`MediaPipelineConfig.outputUrl` 为 `rtmp(s)://` 时走 RTMP；`--headless --rtmp <房间|URL>` |
| MediaMTX ingest 验收 | 完成；v1.23.0 安装/校验、配置、启停脚本；API path ready、RTSP 回读 H.264+AAC、停推后下线 |
| 现代界面 + 自选指标卡 | 完成；独立 UI 子 agent 设计与实现，Lead 审阅/集成；默认 4 卡、最多 8 卡，自选并持久化；预览图见 §8 |
| 音视频/RTMP 界面接线 | 完成；输出目标互斥、麦克风开关/电平、错误 InfoBar、录制/推流状态 |
| 队列/PTS/指标逻辑单测 | 完成；CTest 2/2 通过 |
| 打包入口 | 完成；0.3.0-stage1c 包内含 Qt/FFmpeg/MediaMTX 运行时（见 §7） |
| 自动重连/退避、半开连接、观看端 | **未实现**；HLS/WHEP/边车/信令均为阶段 2–4 |

## 2. 工具安装与校验

| 工具 | 版本/位置 | 校验 |
|---|---|---|
| Go | 1.27.5 windows/amd64，`.tools/go/bin/go.exe` | 官方 go.dev JSON SHA-256：`d32fac0b088b92c35df5c230fd5e8a71f3b68c5196c5c53dd349cbcb989e1847`；本地 zip 匹配 |
| MediaMTX | v1.23.0 windows/amd64，`.tools/mediamtx-v1.23.0/mediamtx.exe` | 官方 `checksums.sha256`：`4bd2a2d5347c9644faa1479aacfb6bd7d376870f4b27a60de829ac8d3c5a1534`；本地 zip 匹配 |
| FFmpeg | 7.1.1 full shared build（Gyan），系统已安装 | 已有 1B 链接/运行验证；1C 链接 libswscale/libavformat/libavcodec/libavutil，QtMultimedia 运行时使用同一套 Gyan DLL |
| MediaMTX 配置 | `deploy/mediamtx/mediamtx.yml` | RTMP 1935 / RTSP 8554 / HLS 8888 / WebRTC 8889 / API 9997；SRT、MoQ 关闭；API 仅 localhost；匿名 publish/read（本地演示，不是生产鉴权） |
| 启停脚本 | `scripts/run-mediamtx.ps1` | 实测启动、停止、API 可用 |

Go 在 1C 运行时不参与；已安装是为你允许的阶段 2/3 做准备。MediaMTX 是**集成**组件，不是自研。

## 3. 关键实现与代码提交

- `audiocapture.{h,cpp}`：`QAudioSource` callback，48 kHz/2ch/Int16；失败返回原因，管线降级仅视频；不阻塞音频回调。
- `mediapipeline.{h,cpp}`：由 1B 的 `VideoPipeline` 更名/扩展为 `MediaPipeline`；PCM 块队列 64（丢最旧）→ AAC 编码线程 → 音频包队列 32（等 20 ms 仍满再丢最旧）；视频队列/编码沿用 1B；mux 线程按 DTS 交错，写本地 FLV 或 RTMP；`--no-audio` 保留仅视频。
- 共享 A/V epoch 修复：首次实测发现视频首 PTS 0.35 s、音频 0 s；定位为 `QAudioSource::start()` 阻塞约 300 ms，把 epoch 建立移动到麦克风启动成功之后；复测视频首 PTS 0.023 s、音频 0.0 s。
- `main.cpp` / `headlessrunner.*`：`--rtmp <房间|URL>`、`--no-audio`；headless 本地成功看文件大小，RTMP 成功看错误/帧/包，不伪造本地文件大小；RTMP 连接拒绝给出提示。
- 打包脚本：0.3.0-stage1c，包含 QtMultimedia 运行库、FFmpeg DLL、MediaMTX exe/config 与启动脚本。
- UI：独立子 agent 先只读设计（对照 Windows 任务管理器性能卡片），Lead 审阅后授权实现；新增 `src/ui/` 24 个文件（12 对：theme/icons/metrics/sparkline/metriccard/cardpicker/statuspill/infobar/toggleswitch/levelmeter/fluentcombobox/elidedlabel），新增 `tests/test_metrics.cpp`；修改 `mainwindow.*`、`previewwidget.*`、`regionselector.cpp`（仅配色圆角）。未引入 QML/WebEngine/第三方 UI 框架。
- 提交粒度：1B 原单一提交已事后拆为 6 个原子提交（core 单测 / 媒体管线 / 录制 UI / headless / 打包 / 文档）；1C 按“安装与工具 / 音频采集 / 核心队列时间轴 / 音频本地 FLV / RTMP / 错误提示 / 界面组件 / 指标逻辑 / 主界面 / 打包 / 文档”拆分。所有提交信息按你的要求使用中文；原有英文提交信息已用 `git filter-branch` 重写为中文（重写前后工作树 diff 为空，代码内容不变；当前历史共 24 个中文提交）。
- 注释约定：代码注释与文档统一中文；技术标识/API/协议/字段/日志原文保留英文。

## 4. 单元测试（必要）

```powershell
pwsh -File scripts/build-capture.ps1 -Test
```

结果：**CTest 2/2 通过**（0.20 s）：

1. `core_tests`：满队列淘汰最旧、close 排空、阻塞消费者唤醒、`peek`、`pushWaitThenDropOldest` 等待/丢弃策略、真实时间轴、共享 epoch、重复/回退钳制。
2. `ui_logic_tests`：最近 1 s 帧率/平均、抓屏耗时、码率、丢帧口径、EMA、60 点窗口、停止后“上次”保留、RTMP/本地标签、音频失败/关闭状态、卡片选择归一化与 INI 持久化。

## 5. 后端实测（必要）

### 5.1 麦克风探针

- 默认输入：`KZ Acoustics M2`；preferred = 48000 Hz / 2ch / Float；请求 48000/2ch/Int16 **支持**。
- 2.5 s 探针：248 次回调、238,080 个 int16 样本；QAudioSource 正常工作。
- 录制时电平一直很低（见 5.2 的 volumedetect），原因判断为当时麦克风/环境近乎静音，不是 AAC 缺包；**听感唇音同步没有有效人声证据**。

### 5.2 本地音视频 10 s（headless，区域 1000×700，30 fps，音频开）

日志摘录：

```text
Audio pipeline active: device='麦克风 (KZ Acoustics M2)' 48000 Hz stereo Int16 -> AAC 128 kbps, shared A/V epoch set after capture start
Headless output started: mode=local-flv ... region=0,0 1000x700 fps=30 duration=10s ... audio=on
Headless session finished: ok=1 ... file_bytes=1684116 capture_frames=302 encoded_frames=302 packets_written=775 raw_dropped=0 packet_dropped=0 audio_active=1 audio_frames=472 audio_packets=473 audio_pcm_dropped=0 timeline_clamps=0 elapsed=10.33s avg_capture_ms=9.35 error=none audio_error=none
```

- 视频 H.264 Constrained Baseline 1280×720 + 音频 AAC LC 48 kHz stereo 128 kbps；FLV 时长 10.090 s。
- 包数：视频 302、音频 473；`packets_written=775` 为总计。
- 视频首 PTS 0.023 s、末 10.063 s；音频首 PTS 0.0 s、末 10.069 s；PTS/DTS 单调不减，钳制 0。
- 视频 rawvideo 解码 exit 0；音频 s16le 解码 exit 0。
- 音轨近乎静音：首次 10 s 本地 FLV 的 volumedetect mean≈-75.0 dB、max≈-40.3 dB。AAC 轨存在；**这不等于听感音画同步已验收**。

### 5.3 RTMP 12 s → MediaMTX（headless，区域 1000×700，30 fps）

- 命令：`LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --region 0,0,1000,700 --fps 30`。
- 客户端 exit 0；361 视频帧、566 音频包、927 包写出；raw/packet/pcm 丢帧 0；`elapsed=12.34s`。
- 推流中 API `GET /v3/paths/list`：`room_labbeam_test` **ready=true**、`tracks=H264,MPEG-4 Audio`、source.type=rtmpConn。
- 推流中 `ffprobe -rtsp_transport tcp rtsp://127.0.0.1:8554/room_labbeam_test`：H.264 Constrained Baseline 1280×720 + AAC LC 48000 Hz 2ch；exit 0。
- 停止后 MediaMTX 日志：`closed: stream unpublished`；API items=0（path 下线）。
- 第二次短测（更新配置后）：`--rtmp labbeam_test2` 6 s，182 帧、286 音频包、468 包写出、丢帧 0；API ready、RTSP h264+aac 48k stereo；停止后下线。

### 5.4 仅视频与错误路径

- `--no-audio` 本地 4 s（640×480）：121 帧/121 包，FLV 271,648 B、4.008 s，只有 H.264 视频轨；exit 0。
- `--rtmp rtmp://127.0.0.1:19399/room_offline`：约 5 s 后启动失败，exit 1；错误信息含输出 URL 与“检查 MediaMTX/RTMP 端口”提示。**无自动重连**；MediaMTX 中途崩溃/重启未测。
- headless 同时给 `--record` 与 `--rtmp`：参数冲突，exit 2、日志明确报错。

## 6. 界面重设计与自测

设计来源：独立子 agent 先做只读提案（3 个布局方向、12 候选卡、token、采样与持久化、风险），Lead 确认方向后实现；Lead 审阅代码、在自有构建目录构建并通过 CTest 2/2。界面效果见 §8。

### 6.1 实现要点

- 顶部：品牌 + “采集控制台” + 阶段徽标「阶段 1C · 录制 / 推流」+「自定义」。
- 指标带：默认 4 张火花线卡 = 实测帧率（最近 1 s 平滑；平均在副标题）、输出码率（写出负载字节增量，不含容器开销）、抓屏耗时、丢帧（raw+pkt+pcm）；最多 8 张；5–8 张自动排成两行（3+2 / 4+4 等）；右栏可滚动、控制卡固定底部。
- 卡片自选：整行可点；1–8 张限制；恢复默认；右键隐藏；每次选择写日志；持久化用 `QSettings(IniFormat)` 写 `<AppLocalDataLocation>\ui.ini`（本机代理会话写原生注册表返回 AccessError，实测 HKCU 无键；INI 实测可写、可恢复）。键 `ui/metricCards`；重启恢复已验证；当前已清空回默认 4 张。
- 预览：深色舞台、圆角、空态、LIVE/IDLE、REC/推流胶囊与计时；来源/分辨率/帧率 chips；路径输入框显示开头、页脚留白修正。
- 右侧：画面卡（采集范围/框选/帧率）；输出卡（本地 FLV / RTMP 推流互斥、路径或房间号/URL+解析地址、麦克风开关+状态+6 格真实电平）；控制卡（开始/停止预览、开始/停止录制或推流、状态）。
- 错误：QMessageBox 全部改为顶部内联 InfoBar（不抢焦点、不阻塞、保留日志与状态行）；成功启动后清除。
- 指标语义：未开始输出显示「—」，不显示假 0；停止后保留“上次”并标注；音频低电平如实显示；阶段 1C 标题/窗口标题。
- 未改采集/编码/封装线程模型与既有状态机流程；保留现有 objectName（供自动化）。

### 6.2 自测结果（子 agent 在 build-ui；Lead 在 build 复跑构建/CTest）

| 项目 | 结果 |
|---|---|
| 构建/单测 | Release 无 warning/error；CTest 2/2 |
| 卡片自选/持久化 | 1/8、8/8 边界禁用正确；恢复默认回 4 张；弹层内空白/禁用行不会误关闭；选择即时生效；重启恢复（2 次）；`ui.ini` 可写可恢复 |
| 本地录制（品牌图源 1280×720、30 fps、约 57 s） | 开始预览→录制→停止→保存→停预览→关窗 exit 0；`ok=1 frames_encoded=1710 packets_written=4382 raw/packet/pcm dropped=0 audio_active=1 audio_frames=2671 audio_packets=2672`；FLV 5,385,703 B；ffprobe = H.264 1280×720 + AAC 48k stereo、57.0 s；抽帧只有自绘品牌图；测试 FLV 已删除 |
| RTMP（MediaMTX 运行中，房间 `labbeam_ui`） | 推流 15.5 s；API `room_labbeam_ui` ready=true、tracks=H264+MPEG-4 Audio；RTSP ffprobe = h264+aac 48k stereo；日志 `RTMP push finished: ok=1 frames=455 packets=1169 audio_active=1 drops=0`；停止后 UI「已停止推流 · 编码 455 帧 · 丢 0」、状态栏「推流已停止」、API 路径下线；成功判定只用 `lastError`+`framesEncoded>0`+`packetsWritten>0`，不看文件大小 |
| InfoBar | 空房间、非法房间（`bad room`）、空本地路径均内联显示 + 写日志，不弹 QMessageBox、不抢焦点；成功启动后清除；非法输入不启动采集/输出 |
| 音频/麦克风 | `--no-audio` 初值：开关关、文案「已关闭 · 仅视频」、码率目标 ≈2.5 Mbps；录制中显示「采集中 · AAC 128k · 音频丢 0」与 6 格真实电平（安静环境 0–1 格，无造波形）；输出中开关禁用；音频卡读真实 `audioLevel`；麦克风不可用降级代码已实现、指标侧单测覆盖，但未用真实硬件强制触发 |
| 8 卡两行 / 最小尺寸 | 4+4、5 卡 3+2 布局正常；右栏滚动、控制固定底部；1040×800 实测布局成立（输出卡下部需滚动） |
| 路径/页脚 | 路径框显示开头；页脚右侧约 20px 留白 |

**未由自动化验证、需要你手点的项**：弹层点击外部关闭、InfoBar × 关闭按钮、卡片右键「隐藏此卡片」、`setRtmpAvailable(false)` 回退 1B、麦克风不可用的真实硬件降级、`--no-audio` 在 GUI 里完成一次录制。Lead 已做最终编译、单测、headless 本地/RTMP 与打包验证；这些鼠标交互项请按下文 §9 手测。

## 7. 打包与独立运行

打包产物：

- 目录：`dist/LabBeamCapture-0.3.0-stage1c/`，约 **237,134,527 字节**（含 Qt Widgets/Multimedia、Qt 平台与多媒体插件、5 个 FFmpeg 运行时 DLL、MediaMTX v1.23.0 的 exe/配置/LICENSE、启动脚本、README）。
- zip：`dist/LabBeamCapture-0.3.0-stage1c.zip`，**99,674,626 字节**；SHA-256：`6F82D2262C858B5288DEB5BB28B0CDC74A0AB625CE5E5E9532D458B3DBF2A160`。
- 包内 `LabBeamCapture.exe` SHA-256：`ECFDAAA59A8F9EB5077BE06E767E19E65F9E249C537E48F8134CC9DE5D07B187`。
- 包内已确认存在：`Qt6Multimedia.dll`、`multimedia/ffmpegmediaplugin.dll`、`multimedia/windowsmediaplugin.dll`、`avcodec-61.dll` 等 5 个 FFmpeg DLL、`mediamtx/mediamtx.exe`、`mediamtx/mediamtx.yml`、`mediamtx/LICENSE`、`启动LabBeam.cmd`、`启动MediaMTX.cmd`、`启动全套.cmd`、`启动采集预览.cmd`（兼容）、`run-capture.cmd`、`README.txt`。

**独立运行验证**（把子进程 PATH 收窄为 `C:\Windows\System32;C:\Windows`，强制只使用包内 Qt/FFmpeg/MediaMTX）：

| 场景 | 结果 |
|---|---|
| 包内 exe 本地 headless 4 s（1000×700，30 fps，音频开） | exit 0；121 帧、312 包、190 音频帧、丢帧 0；FLV 714,049 B、4.074 s；H.264 + AAC 48 kHz stereo；视频/音频解码 exit 0；`audio_active=1`、`audio_error=none` |
| 包内 exe RTMP 8 s（`--rtmp pkg_test`，640×480，30 fps，音频开） | exit 0；242 帧、622 包、379 音频帧、丢帧 0；推流中 API：`room_pkg_test` ready=true、tracks=H264,MPEG-4 Audio；RTSP ffprobe = h264 + aac 48 kHz 2ch；停推后 API items=0 |
| MediaMTX 集成 | 包内自带 `mediamtx/`，可通过 `启动全套.cmd` / `启动MediaMTX.cmd` 启动；1C 验证由 Lead 运行的同一版本 v1.23.0 完成 |
| 本地 FLV 的 stderr 提示 | 包内 headless 本地模式出现 `[flv] Failed to update header with correct duration/filesize`（VFR 本地文件收尾时 FFmpeg 的提示）；文件可播放、ffprobe 时长正确，不影响退出码与解码；1B 的本地录制也属同类 VFR 行为。作为已知提示记录，不隐藏 |

**Qt Creator 构建验证**：本机 Kit 为 `Desktop Qt 6.11.1 MinGW 64-bit`、当前 Release 配置；1C 新增 QtMultimedia 与 26 个界面/测试源文件、版本 0.3.0。Lead 用**干净 PATH、不含 ffmpeg 的 MinGW Makefiles**（与 Qt Creator 同生成器）实测：FFmpeg 通过 WinGet 回退自动找到、QtMultimedia/UI 找到、configure/build 通过、CTest 2/2 通过（构建目录测试后删除）。**未在前台 Qt Creator 界面重建 1C**；如 Qt Creator 没自动重配，请点“构建 → 运行 CMake / Reconfigure”。

## 8. 界面预览图（安全源）

预览采用自绘品牌画面作为 LabBeam 的采集源（source 窗口只用于受控测试，不属于工程），`PrintWindow` 只截 LabBeam 窗口；**未截入真实桌面内容**。首轮尝试中出现的含桌面内容调试截图已删除，不进入 docs。测试期间机器上仍可能有其他应用窗口，故这些图只用于展示 UI 状态，不代表用户真实桌面。

![阶段 1C：RTMP 推流中（默认 4 张指标卡）](phase-1c-ui.png)

![阶段 1C：本地录制中（音视频、麦克风与电平）](phase-1c-record.png)

![阶段 1C：6 张卡的自定义布局（3+2）](phase-1c-cards.png)

- 品牌图源是静态画面，因此实测输出码率约 0.55–0.87 Mbps（x264 对静态内容自然低，不是 2.5 Mbps 目标的失败）；麦克风输入安静，电平为 0–1 格。**数值均为真实采样，没有注水**。
- `phase-1c-ui.png` / `phase-1c-record.png` 的预览区只有自绘品牌图；`phase-1c-cards.png` 是空态图。

## 9. 请你手测（1C）

1. **新包**：解压/打开 `dist/LabBeamCapture-0.3.0-stage1c`，双击 `启动全套.cmd`（先起 MediaMTX 日志窗，2 秒后起 LabBeam）；如只测本地录制，双击 `启动LabBeam.cmd` 即可。
2. **本地音视频**：选「本地 FLV」，麦克风开关保持开，直接点「开始录制 FLV」（会自动起预览）；说几句话，录 5–10 秒后停止；到界面路径找 `labbeam-*.flv`，用播放器确认声音与画面；同时确认 MIC 电平条随说话跳动。若界面提示「麦克风不可用 · 仅视频」，检查 Windows 麦克风权限/选中设备。
3. **RTMP**：确认 MediaMTX 日志窗在运行；输出选「RTMP 推流」，房间填 `demo`（解析为 `rtmp://127.0.0.1:1935/room_demo`），点「开始推流」；应显示推流中计时、指标跳变、MediaMTX 日志出现 `room_demo ... online`；可用 `ffplay rtsp://127.0.0.1:8554/room_demo` 或 `ffprobe` 看 H.264+AAC。停止后 MediaMTX 日志应有 `stream unpublished`。
4. **错误 InfoBar**：RTMP 模式下清空房间号点开始，应出现顶部红色 InfoBar 而不是弹窗；错误地址 `rtmp://127.0.0.1:19399/room_x` 应约 5 秒后报连接失败。
5. **卡片自选**：点「自定义」，取消/勾选几张（试 1 张、8 张边界），恢复默认；退出重启确认选择保留。右键卡片试「隐藏此卡片」。
6. **布局/交互**：窗口拉到最小 1040×800，确认右侧可滚动、控制按钮仍可见；点 InfoBar 的 ×；点弹层外部；录制中试「停止预览」或直接关窗口；试 `--no-audio` 启动后录制一次。
7. **Qt Creator**：在 Release 下点运行（允许重新配置），确认 1C 构建、本地/RTMP 录制推流与 InfoBar 正常。
8. **听感同步**：用可听人声录 10–20 秒，确认口型与声音偏差可接受；若偏差明显，把 FLV 与日志发我，我们再做音频延迟补偿。

## 10. 已知问题与边界

- **麦克风测试近乎静音**：AAC 轨/时间戳成立，但未见有效人声；听感音画同步需你上面的有效人声测试。界面没造假波形。
- **全屏 30 fps 仍不达标**：全屏编码约 26.8–28.2 fps（1B/1C 数据）；区域 1000×700 可达 ~30 fps；品牌图源 1280×720 约 29.9–30.2 fps；60 fps 目标历史实测 53.89 fps；120 fps 编码路径仍未复测。所有 UI 显示真实值。
- **RTMP 无自动重连/退避**；推流途中 MediaMTX 重启、网络断、半开连接未测；连接拒绝约 5 s 报错。停推路径下线已实测。
- **只有 RTMP ingest 验证**：HLS/WHEP 观看端、边车 AAC→Opus、信令、端到端延迟均未实现/未验收；不能用 1C 证明“浏览器可看”。
- 音频固定 48 kHz/立体声/Int16；不重采样、不处理热插拔/设备切换；麦克风失败自动降级仅视频。
- 音频/视频队列实测未满；丢帧策略由单测覆盖，未做人为拥塞注入。AAC 编码器 priming/帧边界会带来几十毫秒级时长差；不能把 PTS 结构对齐说成端到端同步验收。
- 弹层点击外部关闭/InfoBar ×/右键隐藏等鼠标交互未自动化（见 §6.2）。
- 默认本地输出路径仍为 AppLocalDataLocation（本机代理进程写 Videos/Downloads/Temp 被拒）；RTMP 不落盘。
- MediaMTX 本地配置匿名 publish/read、API 仅 localhost；无 Token/RBAC/TLS；媒体 URL 不受保护；不要把本地演示当生产安全方案。
- 本地 FLV 收尾时 stderr 可能出现 `[flv] Failed to update header with correct duration/filesize`（VFR 本地文件的 FFmpeg 提示）；文件可播放、时长正确、解码 exit 0，不影响退出码；不把它当成错误掩盖。
- 旧问题：GamePP 覆盖层注入 GPP64.dll 偶发崩溃；启动即消失先退出 GamePP。Qt 自带 avcodec 与 FFmpeg DLL 冲突已通过 exe 同目录 DLL 解决。
- 自测过程中发现的 QSettings 注册表写入 AccessError 已改为 INI；这是环境限制的规避，已实测可恢复。

## 11. 结论

阶段 1C 的后端核心（麦克风→AAC、音视频共享时间轴、按 DTS 交错、本地音视频 FLV、RTMP 推流）与 MediaMTX ingest 已取得真实本机证据：本地 10 s 音视频文件、RTMP 12 s 推流、RTSP 回读、API 上下线与错误路径均通过；界面由独立子 agent 重做为现代指标带+预览+控制栏，默认 4 张火花线卡、可自选并持久化，音频/RTMP/InfoBar 已接线。仍缺：有效人声的听感同步验证、RTMP 中途断流恢复、观看端/HLS/WHEP/边车/信令（阶段 2）。**请按 §9 手测后确认，再进入阶段 2。**

---
