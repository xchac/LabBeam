# LabBeam

屏幕流媒体链路个人项目：**C++/Qt 采集推流端 + MediaMTX（集成）+ Go 信令 + Go 转码边车 + 静态观看页**。

目标不是堆功能，而是每层数据流都能讲清、每个模块都能演示、自研与集成边界经得起追问。

> **当前进度：阶段 1A — 采集 + 本地实时预览 + 独立打包入口。**
> 阶段 1B/1C（H.264/AAC 编码、FLV/RTMP 推流、音频、MediaMTX 验收）和阶段 2–4（WHEP/HLS、边车、信令、Compose、文档定稿）尚未实现。未实现的能力不会写成“已完成”。

## 现在就能自己启动

### 方式一：双击独立包（推荐先验证）

打开 [dist/LabBeamCapture-0.1.0-stage1a](dist/LabBeamCapture-0.1.0-stage1a)：

- 双击 **`启动采集预览.cmd`** 或 **`LabBeamCapture.exe`**（压缩包：[LabBeamCapture-0.1.0-stage1a.zip](dist/LabBeamCapture-0.1.0-stage1a.zip)）；
- 应用启动后会自动抓取主屏并显示实时预览，右下角显示日志路径；
- 点击「停止预览」停止；选择「选定区域」或「框选区域…」可拖动鼠标选区，Esc 取消；
- 目标帧率下拉选择 **30 / 60 / 120 fps**（默认 30；停止状态下修改后重新开始）。

> 包内已带 Qt 和 MinGW 运行库，不需要安装 Qt，也不需要打开 Qt Creator。
> 不需要 `.tools/` 或 Go/MediaMTX（这些是后续阶段的依赖）。

### 方式二：Qt Creator 里运行

**这台机器已配置好**：项目已选择 Kit `Desktop Qt 6.11.1 MinGW 64-bit`，Debug/Release 都构建并运行过；Qt Creator 当前保持在 **Release** 配置。直接点绿色运行（Ctrl+R）即可，它会重新构建并启动新版本。

- **请用 Release 配置**（左下角显示 Release）：Debug 全屏约 12.7 fps，Release 约 29 fps；Release 才适合看真实性能。
- 换机器/重新克隆后首次配置：
  1. 打开 `capture-client/CMakeLists.txt`（或 `capture-client` 目录）；
  2. 选择 Kit `Desktop Qt 6.11.1 MinGW 64-bit`；
  3. 在底部“项目”模式 → 配置项目里确认 Debug/Release 构建目录后点击 **Configure Project**；
  4. 左下角切到 Release，点击运行。
- 项目配置保存在本机 `capture-client/.qtcreator/CMakeLists.txt.user`（git 忽略）；构建目录在 `capture-client/build/Desktop_Qt_6_11_1_MinGW_64_bit_*`，不与命令行 Ninja 构建混用。

阶段 1A 只依赖 Qt 6 Widgets，不要求 FFmpeg；编码阶段会在 CMake 中加 FFmpeg。

### 方式三：命令行构建 / 重新打包

```powershell
# 构建（Qt 6.11.1 MinGW + Ninja + Qt 自带 CMake 3.30.5）
pwsh -File scripts/build-capture.ps1

# 生成 dist/LabBeamCapture-0.1.0-stage1a/ 和 zip
pwsh -File scripts/package-capture.ps1
```

更细的构建、命令行参数、日志位置和排查方法见 [capture-client/README.md](capture-client/README.md)。

## 当前已验证（真实记录）

| 检查项 | 结果 |
|---|---|
| 你的手测 | 启动包/预览、停止与开始、区域遮罩、修改帧率：**通过**（2026-12-27） |
| Qt Creator | 已配置并实测 Debug/Release 构建运行；Release 全屏目标 30 fps：**平均 29.14 fps，337 帧，失败 0**（11.56 s） |
| 构建 | Qt 6.11.1 MinGW / GCC 13.1.0 / CMake 3.30.5 / Ninja 1.12.1，构建成功 |
| 启动与预览 | 自动预览主屏；打包目录独立运行 33.38 s；构建目录运行 93.27 s |
| 主屏全屏 2560×1440，目标 30 fps | 平均 27.29 fps，平均抓屏 30.99 ms/帧，2545 帧，失败 0（93.27 s） |
| 区域 1000×700，目标 30 fps | 平均 29.99 fps，平均抓屏 10.35 ms/帧，694 帧，失败 0（23.14 s） |
| 区域 1000×700，下拉 60 fps | **平均 58.08 fps，平均抓屏 8.46 ms/帧，528 帧，失败 0**（9.09 s） |
| 区域 1000×700，下拉 120 fps | **平均 89.67 fps，平均抓屏 9.97 ms/帧，2315 帧，失败 0**（25.82 s） |
| 正常关闭 | 多次关闭后日志记录 `Preview stopped`、退出码 0 |
| 编码/推流/音频 | 尚未实现，未测试 |

以上为本机单次实测；120 fps 目标下实测约 89.7 fps，未达到目标，界面/日志显示真实值。测试条件与原始日志摘录见 [docs/acceptance/phase-1a.md](docs/acceptance/phase-1a.md)。**不是产品指标承诺**。

![阶段 1A 界面（停止状态，30/60/120 下拉与指标卡）](docs/acceptance/phase-1a-ui.png)

### ⚠️ 本机实测发现的环境问题

**GamePP（游戏加加）覆盖层会向本应用注入 `GPP64.dll` 并偶发 APPCRASH**（Windows 事件日志 2026-12-27 02:39 的记录显示出错模块为 `GPP64.dll`）。表现为窗口启动 1–2 秒后消失，日志停在 `Preview started` 附近。  
同一份程序在其他启动中稳定运行 93 s / 33 s / 23 s，你的手测和 Qt Creator Release 运行也正常。**如果你启动后窗口很快消失，请先退出 GamePP 或关闭其覆盖层再试**；如果仍复现，请把 `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log` 和现象发我，我们继续定位。详细记录见验收文档。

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

## 自研与集成边界

| 自研 | 集成 |
|---|---|
| C++/Qt 采集界面、区域选择、GDI 采集线程调度、预览最新帧槽、时间戳、后续线程/队列/PTS、编码与推流流程、最小 WS 客户端 | Qt 6、FFmpeg 库、libx264/AAC、Windows GDI/Win32 |
| Go 信令（注册、Token、心跳、房间/会话、指令、静态页托管） | Go 标准库、`gorilla/websocket` |
| Go 边车（路径发现、FFmpeg 进程生命周期、重试、日志） | FFmpeg CLI、libopus |
| 观看页 JS 逻辑（WHEP、HLS 回退、状态） | 浏览器 WebRTC、hls.js |
| CMake、脚本、部署配置、验收与面试文档 | **MediaMTX**（媒体服务器）、MediaMTX 录制开关 |

- MediaMTX 不是自研；HLS/WHEP/RTMP/RTSP 的协议实现与媒体路由归它。
- 转码只发生在自研边车编排的 FFmpeg 进程里；视频不重编码。
- Token 只保护控制面（注册后 WS 鉴权、房间与指令）；媒体地址未做 Token 鉴权，这是当前 MVP 的明确边界，见架构文档 §9.3。

## 目录

```text
LabBeam/
├─ capture-client/        # C++17/Qt 6 采集推流端（当前 1A 已实现）
├─ signaling/             # Go 信令（阶段 3 规划）
├─ transcoder-sidecar/    # Go 转码边车（阶段 2 规划）
├─ web-viewer/            # 静态观看页（阶段 2/3 规划）
├─ deploy/                # MediaMTX 配置 / Docker Compose（阶段 2/4）
├─ scripts/               # 构建、打包脚本（1A 已有）
├─ docs/                  # 架构、面试、验收、工具
├─ dist/                  # 本地打包产物（git 忽略，保留在磁盘）
├─ capture-client/build/  # 本地构建产物（git 忽略）
└─ .tools/                # 后续 Go/MediaMTX 工具（git 忽略）
```

## 文档

- [docs/architecture.md](docs/architecture.md)：Mermaid 架构图、数据流、线程/队列/PTS 设计、边车与信令设计、失败行为、决策记录、自研/集成边界
- [docs/interview.md](docs/interview.md)：3 分钟讲稿与 8 个追问（阶段 1A 草稿，随阶段更新）
- [docs/acceptance/phase-0.md](docs/acceptance/phase-0.md)：环境、用户决策与计划确认
- [docs/acceptance/phase-1a.md](docs/acceptance/phase-1a.md)：当前阶段验收记录、真实数据、已知问题、待你手测项
- [docs/tooling.md](docs/tooling.md)：本机自测方式与 Cua Driver 保留选项
- 各模块 README：[capture-client](capture-client/README.md)、[signaling](signaling/README.md)、[transcoder-sidecar](transcoder-sidecar/README.md)、[web-viewer](web-viewer/README.md)、[deploy](deploy/README.md)

## 后续路线

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1A | 采集 + 预览 + 打包/Qt Creator 入口 | **已实现并验收** |
| 1B | H.264 编码、有界队列、PTS、本地 FLV | 下一步 |
| 1C | AAC 音频、RTMP 推流、MediaMTX ingest 验收 | 待做 |
| 2 | MediaMTX WHEP/HLS、边车、观看页、延迟测量 | 待做 |
| 3 | Go 信令 + C++/观看页接入 + 断线测试 | 待做 |
| 4 | Docker Compose、README/架构/面试定稿、8 问自测 | 待做 |

**下一步（阶段 1B）**：在同一个采集线程/最新帧槽结构上加入 H.264 编码与有界队列，先把视频写成本地 FLV 用 ffprobe/ffplay 验收，再进入 RTMP；同时根据本机数据决定全屏抓屏是否需要降到 720p 输出或调整节拍。详见架构文档 §6.2–6.3。

## 说明

- 本机未安装 Go、Docker/WSL2、MediaMTX；阶段 1C 前会把 Go/MediaMTX 装到 `.tools/`，Docker 根据你的决定再装。Compose 在未实测前不会被写成“已验证”。
- 桌面操作能力（截图/键鼠脚本）只用于我的自测验收；后续可选的 Cua Driver 选型见 [docs/tooling.md](docs/tooling.md)，不接入运行依赖。
