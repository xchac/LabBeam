# LabBeam

屏幕流媒体链路个人项目：**C++/Qt 采集推流端 + MediaMTX（集成）+ Go 信令 + Go 转码边车 + 静态观看页**。

目标不是堆功能，而是每层数据流都能讲清、每个模块都能演示、自研与集成边界经得起追问。

> **当前进度：阶段 1B — 采集 + 本地预览 + H.264 编码 + 有界队列 + 真实 PTS + 本地 FLV 录制 + 独立打包入口。**
> 阶段 1C（AAC 音频、RTMP 推流、MediaMTX ingest 验收）和阶段 2–4（WHEP/HLS、边车、信令、Compose、延迟测量）尚未实现，未实现的能力不会写成“已完成”。

## 现在就能自己启动

### 方式一：双击独立包（推荐先验证）

打开 [dist/LabBeamCapture-0.2.0-stage1b](dist/LabBeamCapture-0.2.0-stage1b)：

- 双击 **`启动LabBeam.cmd`**（或 `run-capture.cmd`；兼容旧名 `启动采集预览.cmd`），压缩包：[LabBeamCapture-0.2.0-stage1b.zip](dist/LabBeamCapture-0.2.0-stage1b.zip)；
- 启动后自动抓主屏并显示实时预览；在「本地录制」行点 **「开始录制 FLV」**（预览未运行时会自动启动预览），再点一次「停止录制」即写出 FLV；
- 默认输出路径显示在界面中，并在录制完成后变成 `已保存 · 编码 N 帧 · 丢 N`：

```text
C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv
```

- 录制参数：H.264 Constrained Baseline / 1280×720 / YUV420P / 目标 2500 kbps / GOP 2 s / B 帧 0；真实采集时间 PTS（VFR）；**无音频**；
- 帧率下拉 **30 / 60 / 120 fps**（默认 30）；停止状态下修改后重新开始预览；
- 采集范围：主屏全屏，或「选定区域」/「框选区域…」拖拽选区（Esc 取消）；`--region` 可直接指定；
- 日志路径在界面右下角。

> 包内已带 Qt/MinGW 运行库和完整 FFmpeg 运行时（含 libx264）；不需要安装 Qt/FFmpeg，也不需要打开 Qt Creator。  
> 不需要 Go/MediaMTX（那些是后续阶段的依赖）。**当前录出的 FLV 只有视频轨，不能当作音视频链路演示。**

### 方式二：Qt Creator 里运行

**这台机器已配置好** Kit `Desktop Qt 6.11.1 MinGW 64-bit`，Debug/Release 均构建运行过；Qt Creator 当前是 **Release** 配置。1B 改了 `CMakeLists.txt` 并新增 FFmpeg 依赖，Qt Creator 下次构建通常会重新配置；直接点绿色运行（Ctrl+R）即可。**我本轮没有在前台 Qt Creator 界面里重建 1B**（尽量不抢你的前台），但已在干净 PATH 下用 MinGW Makefiles 验证 configure/build；若 Qt Creator 没有自动重配，请点“构建 → 运行 CMake”或 Reconfigure。

- **请用 Release**：1A 全屏仅预览时 Debug 约 12.7 fps，Release 约 29 fps。
- 如果 Qt Creator 提示 CMake 需要重新配置，点“运行 CMake / Reconfigure”；如需手动指定 FFmpeg，可在 CMake 配置中设 `FFMPEG_ROOT=<含 include/lib/bin 的 FFmpeg 共享构建目录>`。
- 换机器/重新克隆后首次配置：打开 `capture-client/CMakeLists.txt` → 选择 Kit → 在“项目”模式确认 Debug/Release 构建目录 → **Configure Project** → 左下角 Release → 运行。
- FFmpeg 自动查找顺序：`FFMPEG_ROOT` → PATH 上的 `ffmpeg.exe` 推导 → Gyan FFmpeg WinGet 包目录。我已用“干净 PATH、无 ffmpeg、MinGW Makefiles”模拟 Qt Creator 环境验证 configure/build 通过，并把 FFmpeg DLL 自动复制到 exe 旁。
- 配置保存在本机 [capture-client/.qtcreator/CMakeLists.txt.user](capture-client/.qtcreator/CMakeLists.txt.user)（git 忽略）；Qt Creator 构建目录为 `capture-client/build/Desktop_Qt_6_11_1_MinGW_64_bit_*`，不与命令行 Ninja 构建混用。

### 方式三：命令行构建 / 测试 / 重新打包

```powershell
# 构建（Qt 6.11.1 MinGW + Ninja + Qt 自带 CMake 3.30.5），并跑单元测试
pwsh -File scripts/build-capture.ps1 -Test

# 生成 dist/LabBeamCapture-0.2.0-stage1b/ 和 zip（含 FFmpeg 运行时）
pwsh -File scripts/package-capture.ps1
```

更细的构建、命令行参数、录制参数、日志位置和排查方法见 [capture-client/README.md](capture-client/README.md)。

## 当前已验证（真实记录）

| 检查项 | 结果 |
|---|---|
| **1B headless 区域 1000×700，目标 30 fps，12 s** | 采集 **29.98 fps**，平均抓屏 10.70 ms；编码 361 帧、写出 361 包；raw/packet 丢帧 **0**；FLV 2,900,815 B，时长 12.025 s；H.264 Constrained Baseline 1280×720；纯解码 exit 0 |
| **1B headless 全屏 2560×1440，目标 30 fps，10 s** | 采集 **26.77 fps（未达 30）**；编码 270 / 写出 270，丢帧 0；FLV 2,711,369 B，时长 10.043 s；解码 exit 0 |
| **1B headless 区域 640×480，目标 60 fps，6 s** | 采集 **53.89 fps（未达 60）**；编码 329 / 写出 329，丢帧 0；FLV 538,146 B，时长 6.086 s；解码 exit 0 |
| **1B GUI 端到端**（`--no-activate` + 窗口消息自测，不抢焦点） | 停止 → 点录制自动启动预览并开始录制（全屏 30 fps + 预览）→ 9.88 s 后停止录制，预览继续 → 关闭窗口；编码 276 帧、写出 276 包、丢帧 0、时间轴钳制 0；FLV 3,218,079 B、时长 9.818 s；解码 exit 0；退出码 0 |
| **1B 打包版** | `LabBeamCapture-0.2.0-stage1b` 独立 headless 3 s（640×480）：91 帧 / 30.03 fps / 356,907 B，解码 exit 0；非激活 GUI 启动成功并正常关闭 |
| **单元测试** | BoundedQueue（满队列丢最旧/close 耗尽/唤醒）+ FrameTimeline（真实间隔/钳制）：CTest **1/1 通过** |
| **PTS** | 三个 headless 文件与 GUI 文件 PTS/DTS 单调不减，首帧 PTS=0，时间轴钳制 0；PTS 按真实采样时刻（1 ms 时间基） |
| **构建** | Ninja Release 无警告；模拟 Qt Creator 的 MinGW Makefiles 干净环境 configure/build 通过 |
| 1A 采集/预览（保留） | 仅预览：全屏 27.29 fps（93.27 s）；区域 1000×700 30 fps→29.99、60 fps→58.08、120 fps→89.67；Qt Creator Release 全屏 29.14 fps |
| 音频 / RTMP / MediaMTX / 信令 / WHEP / HLS / 延迟 | **尚未实现，未测试** |

以上均为本机实测（同机还有其它桌面程序），不是产品指标承诺。PTS 真实时间轴使输出为 VFR；`ffprobe` 的 `r_frame_rate`/`avg_frame_rate` 是启发式估值（如 60/1、1000/33、120/1、125/2），以包级 PTS 为准。对 VFR 文件执行 `ffmpeg -i file -f null -` 可能出现 null muxer 的重复 DTS 提示；纯解码校验用 rawvideo/framecrc，已通过。测试 FLV 含桌面内容，已删除；完整命令、日志摘录与问题记录见 [docs/acceptance/phase-1b.md](docs/acceptance/phase-1b.md)。

![阶段 1B 界面（停止状态，含本地录制行）](docs/acceptance/phase-1b-ui.png)

### 1B 自测发现的三个真实问题（已处理/已记录）

1. **Qt 自带的 avcodec 会抢加载**：Qt 6.11 的 bin 目录也有 `avcodec-61.dll`（约 15.9 MB，没有 libx264），优先加载时启动报 `libx264 encoder was not found`。现在构建/打包都把 Gyan FFmpeg 的 5 个 DLL 放在 exe 同目录（Windows 优先 exe 目录），问题解决。
2. **默认输出路径不能想当然**：本机由代理启动的进程向 `Videos`/`Downloads`/`Temp` 写文件会 `Permission denied`，应用数据目录和项目目录可写。默认路径改为 `AppLocalDataLocation\recordings`；界面仍可「浏览…」选其它可写目录，写失败会报错并保留日志。你普通双击启动时权限可能不同，可手测自定义目录。
3. **全屏 30 fps 在编码后仍不达标**：1A 仅预览 27.3–29 fps；1B 加编码/预览后全屏实测 26.8–28.2 fps。区域 1000×700 可达约 30 fps，60 fps 目标实测约 53.9 fps。界面/日志显示真实值，不调数字、不写成承诺。

### ⚠️ 本机实测发现的环境问题（沿用 1A）

**GamePP（游戏加加）覆盖层会向本应用注入 `GPP64.dll` 并偶发 APPCRASH**（Windows 事件日志 2026-12-27 02:39 的记录显示出错模块为 `GPP64.dll`）。表现为窗口启动 1–2 秒后消失，日志停在 `Preview started` 附近。  
同一份程序在其他启动中稳定运行 93 s / 33 s / 23 s，你的手测和 Qt Creator Release 运行也正常。**如果启动后窗口很快消失，请先退出 GamePP 或关闭其覆盖层再试**；如仍复现，把 `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log` 和现象发我。详细记录见 1A 验收文档。

## 目标架构（阶段 4 完成态）

```mermaid
flowchart LR
  C["capture-client（自研）<br/>GDI 采集 · 预览 · H.264/AAC<br/>FLV/RTMP 推流"] -->|RTMP :1935 · room_<id>| M["MediaMTX（集成）<br/>RTMP/RTSP/WHEP/HLS"]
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

**为什么边车走 RTSP 派生路径？** RTMP 音轨是 AAC，WHEP/WebRTC 需要 Opus，而 MediaMTX 只做协议路由/封装转换、不做转码。边车从 `room_<id>` 拉 RTSP，视频直通（`-c:v copy`），只转音频，再发布到 `webrtc_<id>`；WHEP 看派生路径，HLS 回退仍看原路径（AAC）。详细推导与未验证标注见 [docs/architecture.md](docs/architecture.md)。

**当前实际状态**：上图只有 `capture-client` 的 1A/1B 已落地——采集、预览、H.264 编码、有界队列、PTS、本地 FLV 与打包入口；RTMP 推流、MediaMTX、边车、信令、观看页都还没接入。

## 自研与集成边界

| 自研 | 集成 |
|---|---|
| C++/Qt 采集界面、区域选择、GDI 采集线程调度、预览最新帧槽、采样时间戳、有界队列（丢最旧策略）、PTS 时间轴、编码/封装线程编排与停机冲刷、本地录制状态机、headless 验收入口、最小 WS 客户端（后续） | Qt 6、FFmpeg 库（libavformat/libavcodec/libavutil/libswscale）、libx264、AAC/Opus 编码器（后续）、Windows GDI/Win32 |
| Go 信令（注册、Token、心跳、房间/会话、指令、静态页托管） | Go 标准库、`gorilla/websocket` |
| Go 边车（路径发现、FFmpeg 进程生命周期、重试、日志） | FFmpeg CLI、libopus |
| 观看页 JS 逻辑（WHEP、HLS 回退、状态） | 浏览器 WebRTC、hls.js |
| CMake、脚本、部署配置、验收与面试文档 | **MediaMTX**（媒体服务器）、MediaMTX 录制开关 |

- MediaMTX 不是自研；HLS/WHEP/RTMP/RTSP 的协议实现与媒体路由归它。
- 1B 的 H.264 编码由集成的 libx264 完成；**自研的是 encode → queue → mux 的线程/队列/PTS/冲刷编排与错误边界**，以及前端采集与录制界面。不要把它讲成“自己实现了 H.264 编码器”。
- FLV 封装由 FFmpeg libavformat 完成；没有使用 FFmpeg CLI 跑采集或转码。
- Token 只保护控制面（注册后 WS 鉴权、房间与指令）；媒体地址未做 Token 鉴权，这是当前 MVP 的明确边界，见架构文档 §9.3。

## 目录

```text
LabBeam/
├─ capture-client/        # C++17/Qt 6 采集录制端（1A+1B 已实现）
│  └─ tests/              # 队列/时间轴单测（CTest）
├─ signaling/             # Go 信令（阶段 3 规划）
├─ transcoder-sidecar/    # Go 转码边车（阶段 2 规划）
├─ web-viewer/            # 静态观看页（阶段 2/3 规划）
├─ deploy/                # MediaMTX 配置 / Docker Compose（阶段 2/4）
├─ scripts/               # 构建、打包脚本（1B 已更新 FFmpeg/测试）
├─ docs/                  # 架构、面试、验收、工具
├─ dist/                  # 本地打包产物（git 忽略，保留在磁盘）
├─ capture-client/build/  # 本地构建产物（git 忽略）
└─ .tools/                # 后续 Go/MediaMTX 工具（git 忽略）
```

## 文档

- [docs/architecture.md](docs/architecture.md)：Mermaid 架构图、数据流、线程/队列/PTS 设计、边车与信令设计、失败行为、决策记录、自研/集成边界
- [docs/interview.md](docs/interview.md)：3 分钟讲稿与 8 个追问（随阶段更新）
- [docs/acceptance/phase-0.md](docs/acceptance/phase-0.md)：环境、用户决策与计划确认
- [docs/acceptance/phase-1a.md](docs/acceptance/phase-1a.md)：1A 采集/预览验收（历史；含 GamePP 事件）
- [docs/acceptance/phase-1b.md](docs/acceptance/phase-1b.md)：**当前阶段**验收、真实数据、问题、待你手测项
- [docs/tooling.md](docs/tooling.md)：本机自测方式与 Cua Driver 保留选项
- 各模块 README：[capture-client](capture-client/README.md)、[signaling](signaling/README.md)、[transcoder-sidecar](transcoder-sidecar/README.md)、[web-viewer](web-viewer/README.md)、[deploy](deploy/README.md)

## 后续路线

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1A | 采集 + 预览 + 打包/Qt Creator 入口 | **已实现并验收** |
| 1B | H.264 编码、有界队列、PTS、本地 FLV、可操作录制入口 | **已实现并通过自动/GUI 自测，待你手测** |
| 1C | AAC 音频、RTMP 推流、MediaMTX ingest 验收 | 下一步 |
| 2 | MediaMTX WHEP/HLS、边车、观看页、延迟测量 | 待做 |
| 3 | Go 信令 + C++/观看页接入 + 断线测试 | 待做 |
| 4 | Docker Compose、README/架构/面试定稿、8 问自测 | 待做 |

**下一步（阶段 1C）**：在同一个采集/编码结构上加入麦克风采集与 AAC（48 kHz/立体声/128 kbps）、音视频队列与按 DTS 交错、复用现有编码视频并切到 RTMP `rtmp://127.0.0.1:1935/room_<id>`；先把 Go 与 MediaMTX v1.23.0 装到 `.tools/` 或本机，完成 ingest 验收并更新验收记录。音频队列策略、音画时间对齐、连接失败/重试边界需先写清再实现。

## 说明

- 本机已安装 FFmpeg 7.1.1 完整共享构建（含头文件、`.dll.a`、libx264/AAC/Opus 编码器）；**未安装** Go、Docker/WSL2、MediaMTX。1C 前会把 Go/MediaMTX 装上；Docker 根据你的决定再装。Compose 在未实测前不会被写成“已验证”。
- 桌面操作能力（截图/键鼠脚本）只用于自测验收；本轮 1B 自测使用 headless 无窗口模式和 `--no-activate` 窗口消息方式，未占用你的前台输入。Cua Driver 仍是保留选项，不接 MCP、不是运行依赖，见 [docs/tooling.md](docs/tooling.md)。
- 旧包 `dist/LabBeamCapture-0.1.0-stage1a` 仍保留为历史版本；当前请用 `LabBeamCapture-0.2.0-stage1b`。
