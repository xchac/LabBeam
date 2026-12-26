# LabBeam

屏幕流媒体链路个人项目：**C++/Qt 采集推流端 + MediaMTX（集成）+ Go 信令 + Go 转码边车 + 静态观看页**。

目标不是堆功能，而是每层数据流都能讲清、每个模块都能演示、自研与集成边界经得起追问。

> **当前进度：阶段 1C — 采集 + 预览 + H.264/AAC + 音视频交错 + 本地 FLV / RTMP 推流 + MediaMTX ingest + 现代可自选界面。**
> 阶段 2–4（MediaMTX WHEP/HLS 观看链路、Go 转码边车、Go 信令、观看页、Docker Compose、延迟测量）尚未实现，未实现的能力不会写成“已完成”。

## 现在就能自己启动

### 方式一：双击独立包（推荐先验证）

打开 [dist/LabBeamCapture-0.3.0-stage1c](dist/LabBeamCapture-0.3.0-stage1c)，压缩包：[LabBeamCapture-0.3.0-stage1c.zip](dist/LabBeamCapture-0.3.0-stage1c.zip)。

- **只做本地 FLV 录制（含麦克风）**：双击 `启动LabBeam.cmd`（或 `LabBeamCapture.exe`；兼容旧名 `启动采集预览.cmd`）。
- **做 RTMP 推流**：双击 `启动全套.cmd` — 先启动包内的 MediaMTX（弹出一个日志窗口），约 2 秒后再启动 LabBeam；也可分别双击 `启动MediaMTX.cmd` 和 `启动LabBeam.cmd`。
- 界面结构：顶部概览指标带 + 左侧大预览 + 右侧控制栏；指标卡默认 4 张（实测帧率、输出码率、抓屏耗时、丢帧），点右上角「自定义」或右键卡片可勾选 **1–8 张**，选择会持久化；默认保持简洁。
- 输出目标二选一：**本地 FLV** 或 **RTMP 推流**（房间号或完整 `rtmp://` 地址；房间号解析为 `rtmp://127.0.0.1:1935/room_<房间>`）。
- 麦克风默认开启；采集/编码 48 kHz/立体声 AAC 128 kbps；设备不支持或启动失败时自动降级为仅视频并提示。
- 本地默认输出路径（界面显示/可改）：

```text
C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv
```

- 错误改为顶部内联 InfoBar（不弹窗、不抢焦点）；日志路径在页脚。

> 包内已带 Qt（Widgets/Multimedia）、MinGW、FFmpeg 7.1.1 运行时和 MediaMTX v1.23.0（exe/config/LICENSE）——不需要安装 Qt/FFmpeg/MediaMTX，也不需要打开 Qt Creator。  
> 包内 MediaMTX 仅用于本地 RTMP ingest 验收；HLS/WHEP 观看端、边车、信令在阶段 2–4。

![阶段 1C：RTMP 推流中](docs/acceptance/phase-1c-ui.png)

更多图：[本地录制中](docs/acceptance/phase-1c-record.png)、[6 张卡的自定义布局](docs/acceptance/phase-1c-cards.png)。

### 方式二：Qt Creator 里运行

**这台机器已配置好** Kit `Desktop Qt 6.11.1 MinGW 64-bit`，当前为 **Release** 配置。1C 新增了 QtMultimedia、`src/ui/` 组件与测试目标，版本升到 0.3.0；下次构建时 Qt Creator 通常会自动重新配置，然后直接点绿色运行（Ctrl+R）即可。

- **请用 Release**（1A 实测 Debug 全屏约 12.7 fps，Release 约 29 fps）。
- 如未自动重新配置：点“构建 → 运行 CMake”或 Reconfigure；本机 Qt Creator 未在前台重建 1C，Lead 用命令行 Ninja 与干净环境 MinGW Makefiles 验证了构建（见验收文档）。
- 换机器/重新克隆后：打开 `capture-client/CMakeLists.txt` → 选 Kit → Configure Project → Release → 运行。FFmpeg 自动查找顺序：`FFMPEG_ROOT` → PATH 上 ffmpeg → Gyan WinGet 包目录。
- 配置保存在本机 [capture-client/.qtcreator/CMakeLists.txt.user](capture-client/.qtcreator/CMakeLists.txt.user)（git 忽略）；构建目录为 `capture-client/build/Desktop_Qt_6_11_1_MinGW_64_bit_*`。

### 方式三：命令行构建 / 测试 / 打包

```powershell
# 构建（Release，Ninja）并运行 CTest（core_tests + ui_logic_tests）
pwsh -File scripts/build-capture.ps1 -Test

# 启动本机 MediaMTX（RTMP :1935 / RTSP :8554 / HLS :8888 / WebRTC :8889 / API :9997）
pwsh -File scripts/run-mediamtx.ps1
pwsh -File scripts/run-mediamtx.ps1 -Stop

# 打包 dist/LabBeamCapture-0.3.0-stage1c/ 与 zip（含 Qt/FFmpeg/MediaMTX 运行时）
pwsh -File scripts/package-capture.ps1

# 无窗口 headless 验收（不抢焦点）：
# 本地音视频 10 s
capture-client\build\LabBeamCapture.exe --headless --record F:\tmp\av.flv --duration 10 --region 0,0,1000,700 --fps 30
# RTMP 12 s（MediaMTX 先启动）
capture-client\build\LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --fps 30
# 仅视频
capture-client\build\LabBeamCapture.exe --headless --record F:\tmp\video.flv --duration 4 --no-audio
```

更多参数、日志与排查见 [capture-client/README.md](capture-client/README.md) 与 [deploy/README.md](deploy/README.md)。

## 当前已验证（真实记录，2026-12-27）

| 检查项 | 结果 |
|---|---|
| **1C 本地音视频 10 s**（1000×700，30 fps，麦克风开） | 302 视频帧 + 473 AAC 包；总写出 775 包；raw/pkt/pcm 丢帧 0；FLV 1,684,116 B、10.090 s；H.264 Constrained Baseline 1280×720 + AAC LC 48 kHz stereo；视频首 PTS 0.023 s、音频首 PTS 0.0 s；PTS/DTS 单调；视频/音频解码 exit 0 |
| **1C RTMP 12 s → MediaMTX**（`labbeam_test`，1000×700，30 fps） | 客户端 exit 0；361 视频帧、566 音频包、927 包写出、丢帧 0；推流中 API：`room_labbeam_test` ready=true、tracks=H264+MPEG-4 Audio；RTSP ffprobe 读出 H.264+AAC 48 kHz stereo；停推后 path 下线、API items=0 |
| **1C 仅视频**（`--no-audio`，4 s，640×480） | exit 0；121 帧/121 包；FLV 271,648 B、4.008 s，仅 H.264 视频轨 |
| **1C RTMP 错误路径** | 不可达端口约 5 s 后失败、exit 1，错误信息提示检查 MediaMTX；`--record` 与 `--rtmp` 同时给时 exit 2；**无自动重连** |
| **1C 界面：本地录制**（品牌自绘采集源，1280×720，30 fps，约 57 s） | 1710 帧、4382 包、raw/pkt/pcm 丢帧 0、audio_active=1；FLV 5,385,703 B、57.0 s；ffprobe H.264+AAC 48k stereo；停止/关闭正常；测试 FLV 已删 |
| **1C 界面：RTMP 推流**（房间 `labbeam_ui`，约 15.5 s） | 455 帧、1169 包、丢帧 0；API ready、RTSP H.264+AAC；停推后 UI「已停止推流」、API 路径下线；成功判定不看本地文件大小 |
| **1C 界面交互/视觉** | 卡片自选（1–8 边界/恢复默认/重启持久化）、InfoBar（空/非法房间、空路径）、麦克风开关/电平、`--no-audio` 初值、8 卡两行、最小 1040×800；详见 [phase-1c.md](docs/acceptance/phase-1c.md) |
| **单元测试** | CTest **2/2 通过**：`core_tests`（队列/PTS/共享 epoch）+ `ui_logic_tests`（指标口径/EMA/60 点/持久化/音频状态） |
| **工具安装** | Go 1.27.5、MediaMTX v1.23.0 安装到 `.tools/`；zip SHA-256 与官方值匹配 |
| **1B 视频数据（保留）** | 区域 1000×700 / 30 fps / 12 s：29.98 fps、361 帧、丢帧 0、FLV 2,900,815 B；全屏 30 fps：26.77 fps；60 fps 目标：53.89 fps；均见 1B 验收 |
| **1A 采集/预览（保留）** | 仅预览：全屏 27.29 fps；区域 30/60/120 fps → 29.99/58.08/89.67 fps；Qt Creator Release 全屏 29.14 fps |
| 音频 / RTMP / MediaMTX / 信令 / WHEP / HLS / 延迟 | 音频、RTMP、MediaMTX ingest 已实现并实测；**观看端/HLS/WHEP/边车/信令/端到端延迟尚未实现或未验收** |

说明：以上为本机实测（同机有其它桌面程序），不是产品指标承诺。**麦克风测试时输入近乎静音**：AAC 轨存在、时间戳成立，但听感音画同步尚未得到有效人声验证；界面没有伪造波形。输出为 VFR：`ffprobe` 的 `r_frame_rate`/`avg_frame_rate` 是启发式估值，以包 PTS 为准；`ffmpeg -i file -f null -` 可能由 null muxer 打印重复 DTS 提示，纯解码校验改用 rawvideo（视频）与 s16le（音频），均已通过。完整命令、日志摘录与未验证项见 [phase-1c.md](docs/acceptance/phase-1c.md)。

### 测试范围与取舍

- **必要并已完成**：队列/PTS/指标单测 2/2；音频探针；本地音视频编码/封装/PTS/解码；RTMP 推流 + MediaMTX API/RTSP/下线；仅视频与错误路径；界面本地录制/RTMP/InfoBar/卡片持久化冒烟；打包后的独立运行。
- **额外但未阻塞交付的探索性验证**：卡片 1/5/6/8 张布局切换、最小尺寸、弹层点击边界、多轮截图/置顶工具排查、QSettings 注册表写法排查。这些用于视觉与交互 QA，不应无限扩展；后续阶段会按“必要验收 + 少量关键 UI 冒烟”控制节奏。
- **仍需你手测**：真实鼠标下的弹层外点击、InfoBar 关闭按钮、右键隐藏卡片、有效人声听感同步、RTMP 界面推流、`--no-audio` GUI 录制；清单见 [phase-1c.md](docs/acceptance/phase-1c.md) §9。

### ⚠️ 本机已知环境问题

- **GamePP（游戏加加）覆盖层**曾注入 `GPP64.dll` 导致本应用偶发 APPCRASH（1A 记录，Windows 事件日志确认）。启动 1–2 秒内窗口消失或日志停在 `Preview started` 时，先退出 GamePP / 关闭覆盖层再试。
- **Qt 自带 `avcodec-61.dll` 缺少 libx264**：构建与打包都把 Gyan FFmpeg 运行时放在 exe 同目录，避免加载错版本；QtMultimedia 也使用同一套 Gyan FFmpeg（1C 实测音频正常）。
- **目录写入限制**：本机由代理启动的进程向 Videos/Downloads/Temp 写入会被拒（Permission denied）；默认本地输出在应用数据目录，RTMP 不落盘，可浏览选择其它可写目录。
- **QSettings 注册表写入**在本机代理会话返回 AccessError（HKCU 无键），所以卡片选择持久化改用 `ui.ini`（与 `capture.log` 同目录，实测可写、可恢复）。

## 目标架构（阶段 4 完成态）

```mermaid
flowchart LR
  C["capture-client（自研编排）<br/>GDI 采集 · 预览 · H.264/AAC<br/>本地 FLV / RTMP 推流"] -->|RTMP :1935 · room_<id>| M["MediaMTX（集成）<br/>RTMP/RTSP/WHEP/HLS"]
  M -->|RTSP :8554 · room_<id>| S["transcoder-sidecar（自研编排）<br/>FFmpeg：H.264 copy + AAC→Opus"]
  S -->|RTSP 发布 · webrtc_<id>| M
  M -->|WHEP :8889 · webrtc_<id>| V["web-viewer（自写 JS）<br/>WHEP 优先 / HLS 回退"]
  M -->|HLS :8888 · room_<id>| V
  C -.->|WS/HTTP :8080| G["signaling（自研）<br/>Token · 心跳 · 房间 · 指令"]
  V -.->|WS/HTTP :8080| G
  classDef self fill:#dbeafe,stroke:#2563eb,color:#0f172a
  classDef integ fill:#ffedd5,stroke:#d97706,color:#0f172a
  class C,S,G,V self
  class M integ
```

**当前实际状态**：采集端 1A/1B/1C 已落地（GDI 采集、预览、H.264/AAC、音视频交错、本地 FLV/RTMP、现代指标界面）；MediaMTX 已安装并验证 RTMP ingest、RTSP 回读、API；转码边车、信令、观看页、WHEP/HLS 观看、延迟测量、Compose 均未实现。

**为什么边车走 RTSP 派生路径？** RTMP 音轨是 AAC，WHEP/WebRTC 需要 Opus，而 MediaMTX 只做协议路由/封装转换、不做转码。边车从 `room_<id>` 拉 RTSP，视频直通（`-c:v copy`），只转音频，再发布到 `webrtc_<id>`；WHEP 看派生路径，HLS 回退仍看原路径（AAC）。详细推导见 [docs/architecture.md](docs/architecture.md)。

## 自研与集成边界

| 自研 | 集成 |
|---|---|
| C++/Qt 采集界面、区域选择、GDI 采集线程调度、预览最新帧槽、采样时间戳、有界队列与丢帧策略、PTS 时间轴、音频采集编排、AAC 编码编排、音视频按 DTS 交错、编码/封装线程、停机冲刷、本地/RTMP 双输出、录制/推流状态机、指标卡界面与持久化、headless 验收入口 | Qt 6（Widgets/Multimedia）、FFmpeg 库（libavformat/libavcodec/libavutil/libswscale，**libx264、AAC 编码器、FLV 封装器、RTMP 协议**）、Windows GDI/Win32 API |
| Go 信令、Token、心跳、房间/会话、指令、静态页托管（阶段 3） | Go 标准库、`gorilla/websocket`（阶段 3） |
| Go 边车：路径发现、FFmpeg 进程生命周期、重试、日志（阶段 2） | FFmpeg CLI、libopus、MediaMTX RTSP/API |
| 观看页 JS 逻辑：WHEP、HLS 回退、状态（阶段 2/3） | 浏览器 WebRTC、hls.js |
| CMake、脚本、MediaMTX 配置（非 MediaMTX 本体）、验收与面试文档、界面设计方案 | **MediaMTX**（媒体服务器）、MediaMTX 录制开关（阶段 2） |

- MediaMTX 不是自研；HLS/WHEP/RTMP/RTSP 的协议实现与媒体路由归它。
- H.264/AAC 编码器与 FLV/RTMP 封装传输是 FFmpeg 的；**自研的是采集、队列、PTS、音视频交错、线程/停机编排、录制/推流交互、指标界面和验收工具**。不要把编码器/封装器讲成自研。
- 界面由独立子 agent 先做只读设计提案（对照 Windows 任务管理器性能卡片），Lead 审阅后实现并集成；设计文档与验收见 `docs/acceptance/phase-1c.md`。
- Token 只保护控制面（阶段 3）；当前 MediaMTX 本地配置匿名 publish/read、API 仅 localhost，媒体地址没有 Token 保护。

## 目录

```text
LabBeam/
├─ capture-client/        # C++17/Qt 6 采集推流端（1A+1B+1C 已实现）
│  ├─ src/ui/             # 主题、图标、火花线指标卡、自选弹层、InfoBar 等界面组件
│  └─ tests/              # test_core（队列/PTS）、test_metrics（指标逻辑）
├─ signaling/             # Go 信令（阶段 3 规划）
├─ transcoder-sidecar/    # Go 转码边车（阶段 2 规划）
├─ web-viewer/            # 静态观看页（阶段 2/3 规划）
├─ deploy/                # MediaMTX 配置（1C 已用）/ Docker Compose（阶段 4）
├─ scripts/               # 构建、打包、MediaMTX 启停脚本
├─ docs/                  # 架构、面试、验收、工具
├─ dist/                  # 本地打包产物（git 忽略）
├─ capture-client/build/  # 命令行构建产物（git 忽略）
└─ .tools/                # Go / MediaMTX 等本机工具与下载（git 忽略）
```

## 工程约定（1C 起）

- **git 提交信息用中文**，不使用英文 Conventional Commits 风格；按功能拆分提交，不把多类功能塞进一个大提交（1B 原单一提交已事后拆成 6 个原子提交，1C 继续拆分）。技术标识/API/文件路径保留英文。
- **文档与代码注释用中文描述**；协议名、API、字段、命令、日志与用户可见字符串保留英文。UI 组件注释由子 agent 与 Lead 统一中文化。
- **数据诚实**：只写测到的；未测就写“未测”。不伪造延迟/码率/波形/音画同步；Mac 麦克风安静就显示低电平。
- **截图隐私**：UI 预览图用自绘品牌图作为采集源，不截真实桌面；含桌面内容的调试图/测试 FLV 验收后删除。测试 FLV 一律不保留。
- **验证节奏**：必要验收（单测、端到端真数据、错误路径、打包）必须做；视觉/交互做关键冒烟即可，不做无限穷举。

## 文档

- [docs/architecture.md](docs/architecture.md)：目标架构、数据流、线程/队列/PTS/音视频交错、MediaMTX 集成、边车/信令设计、失败行为、决策记录、自研/集成边界
- [docs/interview.md](docs/interview.md)：3 分钟讲稿、60 秒版本、Q1–Q9 与追问、踩坑清单、简历措辞（阶段 1C 草稿）
- [docs/acceptance/phase-1c.md](docs/acceptance/phase-1c.md)：**当前阶段**验收、真实数据、UI/打包验证、已知问题、待你手测
- [docs/acceptance/phase-1b.md](docs/acceptance/phase-1b.md)：1B 视频/H.264/本地 FLV 验收（历史）
- [docs/acceptance/phase-1a.md](docs/acceptance/phase-1a.md)：1A 采集/预览验收（历史；含 GamePP 事件）
- [docs/acceptance/phase-0.md](docs/acceptance/phase-0.md)：环境、用户决策与计划确认
- [docs/tooling.md](docs/tooling.md)：自测方式、窗口消息/无窗口模式与 Cua Driver 保留选项
- 模块说明：[capture-client](capture-client/README.md)、[deploy](deploy/README.md)、[signaling](signaling/README.md)、[transcoder-sidecar](transcoder-sidecar/README.md)、[web-viewer](web-viewer/README.md)

## 后续路线

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1A | 采集 + 预览 + 打包/Qt Creator 入口 | **已实现；你已手测通过** |
| 1B | H.264、有界队列、PTS、本地 FLV、录制入口 | **已实现并内部自测；功能已被 1C 覆盖，待你手测确认** |
| 1C | AAC 音频、音视频交错、RTMP 推流、MediaMTX ingest、现代可自选界面 | **已实现并内部/打包自测；待你手测确认** |
| 2 | MediaMTX 原路径 HLS/WHEP 验证、Go 边车 AAC→Opus、RTSP 派生路径、观看页、延迟测量 | 下一步 |
| 3 | Go 信令 + C++/观看页接入 + 断线测试 | 待做 |
| 4 | Docker Compose、README/架构/面试定稿、8 问自测 | 待做 |

**下一步（阶段 2）**：先验证原路径 `room_<id>` 的 HLS/WHEP 行为，再写 Go 边车（轮询 MediaMTX API → FFmpeg RTSP 拉流、视频 copy、AAC→Opus → RTSP 发布 `webrtc_<id>`）与静态观看页；Go 已安装到 `.tools/go`，MediaMTX 已能 RTMP ingest/RTSP 回读。Docker/WSL 仍未安装，阶段 4 再决定。

## 说明

- 本机已安装 FFmpeg 7.1.1、Go 1.27.5、MediaMTX v1.23.0；**未安装** Docker/WSL2。Compose 未在本机验证前不会写成“已验证”。
- 1C 没有实现自动重连、推流中途恢复、观看端/HLS/WHEP 验收、延迟测量；不要把这些说成已完成。
- 桌面操作能力只用于自测验收；本轮全部后台/无窗口或 `--no-activate`，未占用你的前台键鼠。UI 预览图使用受控自绘品牌源并 `PrintWindow` 只截应用窗口。Cua Driver 仍是保留选项，不接 MCP、不是运行依赖。
- 旧包 `dist/LabBeamCapture-0.2.0-stage1b`、`0.1.0-stage1a` 保留为历史；当前请用 `LabBeamCapture-0.3.0-stage1c`。
