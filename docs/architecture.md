# LabBeam 架构设计

> 更新：2026-12-27。**当前已实现到阶段 1B（采集 + 本地预览 + H.264 + 有界队列 + 真实 PTS + 本地 FLV 录制 + 打包入口）**。文中带“规划/待阶段 X”的内容是目标设计，不是已交付能力；完成并实测后会逐项改成“已实现”，并同步到 `README.md` 与 `docs/acceptance/`。

## 1. 项目定位

LabBeam 是一条“采集端 → 媒体服务器 → 浏览器”的屏幕流媒体链路：

- **自研**：C++/Qt 采集推流客户端、Go 信令服务、Go 转码边车编排、静态观看页逻辑、部署/验收脚本与文档。
- **集成**：MediaMTX（媒体服务器）、Qt（UI/音频采集）、FFmpeg（编解码/封装/协议库与 CLI）、libx264/AAC/Opus、`gorilla/websocket`、浏览器 WebRTC、hls.js、Windows GDI。

设计优先级：**可讲清 > 功能多；每层边界清楚；每个结论有命令/日志支撑；没有实测的数据不写成结论。**

## 2. 目标总览

```mermaid
flowchart LR
  subgraph HOST["宿主机 · 交互式桌面（采集端必须在宿主机运行）"]
    C["capture-client（自研编排）<br/>C++17 · Qt 6 · GDI 采集线程<br/>已实现：1A 预览 + 1B H.264→本地 FLV<br/>规划：AAC + RTMP 推流"]
    B["web-viewer（自写 JS 逻辑）<br/>浏览器 WebRTC(WHEP) 优先<br/>hls.js 回退"]
  end

  subgraph SRV["服务端 · 原生进程或 Docker Compose（阶段 4）"]
    M["MediaMTX v1.23.0（集成）<br/>RTMP/RTSP 接入 · WHEP · HLS<br/>不转码"]
    S["transcoder-sidecar（自研编排）<br/>监听路径状态 · 管理 FFmpeg 进程<br/>AAC → Opus"]
    G["signaling（自研）<br/>注册 · Token · 心跳 · 房间 · 指令<br/>静态观看页托管"]
  end

  C -- "RTMP :1935 · room_&lt;id&gt;<br/>H.264 + AAC" --> M
  M -- "RTSP :8554 · room_&lt;id&gt;" --> S
  S -- "RTSP publish :8554 · webrtc_&lt;id&gt;<br/>H.264 + Opus（视频 copy）" --> M
  M -- "WHEP :8889 · webrtc_&lt;id&gt;" --> B
  M -- "HLS :8888 · room_&lt;id&gt;<br/>H.264 + AAC" --> B

  C -. "WS/HTTP :8080" .-> G
  B -. "HTTP/WS :8080" .-> G
  G -. "静态资源 :8080" .-> B

  classDef self fill:#dbeafe,stroke:#2563eb,color:#0f172a,stroke-width:1.5px
  classDef integ fill:#ffedd5,stroke:#d97706,color:#0f172a,stroke-width:1.5px
  class C,S,G,B self
  class M integ
```

**图例**：蓝色节点由我编写/编排；橙色节点是集成的 MediaMTX。`capture-client` 内使用 FFmpeg 库，`sidecar` 内启动 FFmpeg CLI，`browser` 内使用浏览器 WebRTC 与 hls.js，`signaling` 内使用 `gorilla/websocket`——这些库属于集成，不冒充自研。

> 当前进度：图中只有 `capture-client` 的 1A/1B 部分是真实可运行的（采集、预览、H.264 编码、有界队列、PTS、本地 FLV）；RTMP 推流、MediaMTX、边车、信令、观看页以及音频均为后续阶段。1B 的自研/集成边界：**编码器用 FFmpeg libx264，FLV 用 libavformat；自研的是采集/队列/PTS/编码-封装线程编排与停机冲刷**。

## 3. 数据流

### 3.1 推流与观看主链路（目标）

1. `capture-client` 采集主屏或选定区域，本地预览；阶段 1B **已实现**画面 H.264 编码并封装成本地 FLV（无音频）；阶段 1C 再加入麦克风 AAC 与 RTMP 推送到 MediaMTX 的 `room_<id>`。
2. MediaMTX 接收 RTMP；原始路径 `room_<id>` 直接提供 HLS（H.264 + AAC），并通过 RTSP 提供给边车读取。
3. `transcoder-sidecar` 发现 `room_<id>` 就绪后启动 FFmpeg：视频 `-c:v copy` 不重编码，音频 AAC→Opus，再通过 RTSP 发布到派生路径 `webrtc_<id>`。
4. 观看页优先请求 WHEP：MediaMTX 从 `webrtc_<id>` 输出 WebRTC（H.264 + Opus）给浏览器。
5. WHEP 失败或超时，观看页回退到 HLS：`room_<id>/index.m3u8`（H.264 + AAC）。
6. 控制面信令不接触媒体数据：注册发 Token、WebSocket 鉴权/心跳、房间加入、开始/停止推流指令。

### 3.2 为什么边车走 RTSP 派生路径（决定 Q1/Q3 的关键）

- RTMP/FLV 生态里通常用 AAC 承载音频；浏览器 WebRTC/WHEP 需要 Opus（MediaMTX 的 WebRTC 读取端还支持 G722/G711，但不接收 AAC）。
- MediaMTX 本身**不做 AAC→Opus 转码**；它负责协议路由、封装转换和分发。官方给出的思路是外部 FFmpeg 转码后重新发布到另一个路径，RTSP 路径支持发布 Opus。
- 因此不让边车去修改原始 RTMP 流，而是：
  - 原始路径 `room_<id>`：H.264 + AAC，用于 RTMP ingest 与 HLS 回退；
  - 派生路径 `webrtc_<id>`：边车从 `room_<id>` 拉 RTSP，视频直通，只把音频转成 Opus，再通过 RTSP 发布；WHEP 只指向派生路径。
- 这样视频只编码一次（采集端），边车不二次编码视频；证据链清晰。HLS 与 WebRTC 的音频路径也各自明确。

参考：[MediaMTX RTSP clients](https://mediamtx.org/docs/publish/rtsp-clients)、[MediaMTX WebRTC forwarding codec table](https://mediamtx.org/docs/forward/webrtc)、[MediaMTX discussion #1723](https://github.com/bluenviron/mediamtx/discussions/1723)。**此链路尚未在本机验证，阶段 2 第一步先用手工 FFmpeg 命令验证，再写编排。**

### 3.3 控制流（阶段 3 规划）

- HTTP：注册/取 Token、访问静态观看页。
- WebSocket：鉴权、心跳、房间加入/离开、指令与事件。
- Token 仅保护控制面；媒体地址未做鉴权，详见 §9。

## 4. 组件职责

| 组件 | 状态 | 职责 | 不负责 |
|---|---|---|---|
| `capture-client` | 1A/1B 已实现；1C（AAC+RTMP）规划 | 屏幕采集、预览、H.264 编码、本地 FLV 录制、PTS 时间轴、线程/队列、录制状态/冲刷；阶段 1C 加 AAC/RTMP；阶段 3 加控制面 WS 客户端 | 不做媒体服务器，不做 WebRTC/HLS |
| MediaMTX | 阶段 2 集成 | RTMP/RTSP 接入、路径管理、RTSP 转发、WHEP、HLS、可选录制开关 | 不做转码、不做信令/房间/鉴权 |
| `transcoder-sidecar` | 阶段 2 规划 | 轮询 MediaMTX API、发现源路径、拉起/回收 FFmpeg、重试退避、日志 | 不重编码视频，不做媒体分发 |
| `signaling` | 阶段 3 规划 | 注册、Token、心跳、在线状态、房间/会话、指令、静态观看页托管 | 不转发媒体、不做媒体鉴权、不做持久化业务数据 |
| `web-viewer` | 阶段 2/3 规划 | WHEP 优先、HLS 回退、房间状态、指令入口 | 不做转码，不自己实现播放器协议栈 |
| 部署/脚本/文档 | 1A 已提供构建/打包脚本；阶段 4 补 Compose | 可重复构建、启动、验收记录、面试材料 | 不把未验证的 Compose 说成已验证 |

## 5. 端口、路径与命名

| 用途 | 约定 | 状态 |
|---|---|---|
| 本地 FLV 录制 | 默认 `AppLocalDataLocation\recordings\labbeam-<timestamp>.flv`（本机 `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\`），可在界面浏览修改 | **1B 已实现** |
| RTMP ingest | `rtmp://127.0.0.1:1935/room_<roomId>` | 阶段 1C/2 |
| RTSP | `rtsp://127.0.0.1:8554/room_<roomId>`、`rtsp://127.0.0.1:8554/webrtc_<roomId>` | 阶段 2 |
| HLS 回退 | `http://127.0.0.1:8888/room_<roomId>/index.m3u8` | 阶段 2 |
| WHEP | `http://127.0.0.1:8889/webrtc_<roomId>/whep` | 阶段 2 |
| MediaMTX API | `http://127.0.0.1:9997/v3/paths/list` | 阶段 2 |
| 信令 + 观看页 | `http://127.0.0.1:8080/` | 阶段 3 |
| WebRTC 本地 UDP | `8189/udp`（Docker 时需映射） | 阶段 4 |
| 日志（采集端） | `QStandardPaths::AppLocalDataLocation`；本机实测在 `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log`，界面右下角会显示实际路径 | 1A 已实现 |

- `roomId` 规则：`[A-Za-z0-9_-]{1,32}`。
- 用扁平路径名 `room_<id>` / `webrtc_<id>`，不依赖多层路径解析，方便日志检索和 API 过滤；`webrtc_` 前缀让边车能排除自己发布的路径，避免自激。
- 路径与 URL 的推导由信令服务统一完成，观看页不自行拼接当前环境地址。

## 6. 采集端设计

### 6.1 阶段 1A 已实现（保留）

- 采集：Win32 GDI `CreateDIBSection + BitBlt`（优先 `SRCCOPY | CAPTUREBLT`，失败回退 `SRCCOPY`），在独立 `std::thread` 中运行；主屏全屏或物理像素区域；目标帧率下拉 30 / 60 / 120 fps（默认 30，采集实现上限 120）。
- 节拍：`steady_clock` 单调节拍；超时后不补发（不会为了追帧突发），因此跳过的帧在时间线上是真实缺口。
- 预览：采集线程把帧写入 `LatestFrameSlot`（单槽、只保留最新帧）；GUI 定时取最新帧绘制。GUI 慢只影响预览刷新，不阻塞采集线程，也不会产生无界的信号/队列积压。
- 区域选择：主屏全屏覆盖遮罩，鼠标拖拽选区，Esc 取消；逻辑坐标按 `devicePixelRatio` 转成物理像素。另提供 `--region x,y,w,h` 命令行入口便于自动验收。
- 日志：`qInfo/qWarning/qCritical` 同时写入文件并以 1 Hz 输出真实统计；启动/停止/错误均有记录。
- 入口：Qt Creator CMake 工程、独立打包目录（Qt/编译器运行库齐全）与命令行参数。

**本机实测（阶段 1A 验收数据，非承诺值）**：

| 场景 | 目标 | 实测（日志平均值） | 备注 |
|---|---|---|---|
| 主屏全屏 2560×1440 | 30 fps | 27.29 fps；平均抓屏 30.99 ms/帧；2545 帧；失败 0 | 运行 93.27 s；同时有其他桌面程序；仅预览，无编码/推流 |
| 主屏区域 1000×700 | 30 fps | 29.99 fps；平均抓屏 10.35 ms/帧；694 帧；失败 0 | 运行 23.14 s；仅预览 |
| 主屏区域 1000×700 | 60 fps（下拉） | 58.08 fps；平均抓屏 8.46 ms/帧；528 帧；失败 0 | 运行 9.09 s；仅预览 |
| 主屏区域 1000×700 | 120 fps（下拉） | 89.67 fps；平均抓屏 9.97 ms/帧；2315 帧；失败 0 | 运行 25.82 s；未达 120；仅预览 |
| 打包 exe 启动 | — | 能启动并自动预览；曾在 33.38 s 运行中记录 28.07 fps / 30.48 ms | 另有受本机 GamePP 覆盖层注入崩溃干扰的记录，见验收文档 |

原始记录与异常说明：[docs/acceptance/phase-1a.md](acceptance/phase-1a.md)。

### 6.2 线程与有界队列（阶段 1B 视频部分已实现；音频/RTMP 为 1C 规划）

```mermaid
flowchart LR
  GUI["GUI 线程<br/>预览/按钮"] --- SLOT["LatestFrameSlot<br/>单槽最新帧（1A）"]
  CT["采集线程<br/>GDI + 采样时间戳（1B）"] --> SLOT
  CT --> QRAW["视频原始帧队列<br/>有界 8 帧 · 满丢最旧（1B）"]
  QRAW --> VE["视频编码线程<br/>sws_scale → YUV420P + libx264（1B）"]
  VE --> QV["视频包队列<br/>有界 32 包 · 满丢最旧（1B）"]
  AT["音频线程：QAudioSource → AAC<br/>（1C 规划）"] --> QA["音频包队列 有界 32 包<br/>满：短等后丢最旧（1C 规划）"]
  QV --> MUX["封装/推流线程<br/>1B：本地 FLV；1C：按 DTS 交错 → RTMP"]
  QA -.->|1C 规划| MUX
```

**阶段 1B 已实现（视频/本地 FLV）**：

- **采集**：保留 1A 采集线程；每帧除写入 `LatestFrameSlot` 外，通过线程安全的 `FramePipelineHub` 交给当前录制管线；未录制时 hub 为空，不产生队列开销。`CaptureFrame::capturedAt` 取采样起点。
- **视频原始帧队列**：容量 8；满时丢弃最旧帧并计数；生产者 `submitFrame()` 不阻塞。
- **视频编码线程**：`libswscale` 转 YUV420P 并等比缩放到 1280×720、居中补黑边（1000×700 → 1028×720，左右各 126）；`libx264` 实际参数：Constrained Baseline、preset `veryfast`、tune `zerolatency`、B 帧 0、GOP 2 s（30 fps 时 60）、目标 2500 kbps、`AV_CODEC_FLAG_GLOBAL_HEADER`。每个 `AVFrame` 的 PTS 由 `FrameTimeline` 按采样时刻计算（1 ms 时间基）。
- **视频包队列**：容量 32；满时丢最旧并计数；编码线程把 `AVPacket` 推入，封装线程消费。
- **1B 封装线程**：独占 `AVFormatContext`，把编码包时间戳换算到 FLV 流时间基后 `av_interleaved_write_frame` 写本地 FLV；包装队列结束后写 trailer、关闭文件。1B **未用** `av_interleaved_write_frame` 做音视频交错（因为无音频），1C 才加入音视频按 DTS 交错。
- **停机顺序（1B 已实现）**：摘除 hub（停止接收新帧）→ close 原始帧队列 → 编码线程处理剩余帧、flush x264、close 包队列 → 封装线程写剩余包与 FLV trailer → join；停止预览/关闭窗口先执行同一路径再停采集。headless 模式先停采集再关管线。
- **错误处理（1B 已实现）**：打开文件/写头/`sws_getContext`/send_frame/receive_packet/写包/trailer 失败均记录 FFmpeg 错误文本并置 failed；GUI 每 200 ms 检查并在失败时收尾、弹窗、保留预览；headless 以非零退出码结束。
- **验证（1B 已完成）**：队列与时间轴单测；三组 headless 实际录制；GUI 停止/录制/停止录制/关闭端到端；ffprobe、包级 PTS/DTS 单调、rawvideo 全量解码。数据见 §6.4 与 `docs/acceptance/phase-1b.md`。

**阶段 1C 规划（尚未实现，别当作已有能力）**：

- **音频**：`QtMultimedia` 的 `QAudioSource` 采麦克风；必要时用 `libswresample` 归一到 48 kHz/立体声；FFmpeg 原生 AAC，初始 128 kbps。音频线程同时完成采集与编码，包进入音频队列（容量 32，约 0.68 s）；满时先短暂等待（如 20 ms），仍满则丢最旧包并计数。
- **封装/推流**：封装线程从视频/音频队列按较小 DTS 取包、交错写 FLV/RTMP；1B 的单视频本地文件封装是它的前置实现。RTMP 连接失败/重试/重连（重开 RTMP、重送 FLV 头/SPS/PPS、退避）在 1C 至少做到明确报错与手动重试，自动重连放阶段 3/4 加固；不能把计划写成已实现。
- **验证目标**：ffprobe 拉出 H.264+AAC、连续解码无错误、媒体时长与运行时长一致、MediaMTX ingest 路径 ready。

### 6.3 PTS 与时间戳（阶段 1B 视频已实现；音频为 1C 规划）

- 采集端用 `steady_clock` 记录每帧 `capturedAt`。**1B 实现时改为在采样起点（`frameStart`）取值**；1A 曾取像素拷贝完成时刻。抓屏耗时仍按完成时刻统计，不再叠加进 PTS。`FrameTimeline` 把 `capturedAt - 首帧 sampledAt` 换算为毫秒，首帧 PTS=0，重复/回退钳制为上一帧 +1 ms 并计数（本机 1B 全部为 0）。
- **已实现**视频流 `time_base = 1/1000`，编码器 PTS 直接使用 `FrameTimeline` 的毫秒值；FLV 流时间基 1/1000，封装线程按流时间基做 `av_packet_rescale_ts`；关闭 B 帧，DTS=PTS。
- **1C 规划**：音频 PTS = 首帧起始偏移 + 累计采样数 / 采样率；音频流 `time_base = 1/sample_rate`；封装线程按较小 DTS 取包，FLV muxer 负责时间基换算。音频与视频必须共享同一起始 epoch，这部分尚未实现、未验证。
- 为什么不按“帧序号 / 帧率”：采集会因调度或负载丢帧；用真实时间戳时，FLV 时间轴保留这些缺口，音画不会因编码变慢而整体漂移。1A 的“跳过节拍不补发”就是为这个时间轴服务。
- **1B 实测**（详见验收）：30 fps 区域 PTS 间隔最小/平均/最大 10.0/33.4/62.0 ms；全屏 26.0/37.3/59.0 ms；60 fps 区域 5.0/18.5/35.0 ms。包级 PTS/DTS 单调不减，首帧 0，时长与运行时长一致。因为使用真实采样时间，输出为 VFR；`ffprobe` 的 `r_frame_rate`/`avg_frame_rate` 是估值，不是目标帧率承诺。
- **验收注意**：对 VFR 文件执行 `ffmpeg -i file -f null -`，null muxer 可能打印重复 DTS 提示；纯解码验证用 `-f rawvideo -pix_fmt yuv420p -y NUL` 或 `-f framecrc -`，已通过。1C 再验证音频 PTS 与音画时长/漂移，不预设未测阈值。

### 6.4 阶段 1B 已实现与实测（2026-12-27）

**实现清单**：

- FFmpeg 7.1.1 共享开发包链接（avformat/avcodec/avutil/swscale）+ 运行时 DLL 随 exe/包分发；CMake 自动发现 + 干净 PATH 回退验证。
- `BoundedQueue<T>`（drop-oldest、close 后耗尽、阻塞 pop、计数）与 `FrameTimeline`（真实间隔/钳制）纯 C++ 单测。
- `VideoPipeline`：采集→原始帧队列→sws_scale/x264→包队列→FLV；独立编码/封装线程；停止时冲刷编码器并写 trailer；FFmpeg 错误文本、队列丢帧/写出统计。
- 录屏 UI：输出路径（默认应用数据目录）、浏览、开始/停止录制、状态、自动启动预览、停止预览/关闭窗口先收尾；失败弹窗。
- headless 后台验收入口（无窗口、不抢焦点）；`--no-activate` GUI 非激活模式。
- 打包 0.2.0-stage1b（含 FFmpeg 运行时）与 CTest。

**实测数据（Release，非承诺）**：

| 场景 | 采集实测 | 编码/写出/丢帧 | 文件与时长 | 备注 |
|---|---|---|---|---|
| headless 区域 1000×700，30 fps，12 s | **29.98 fps**，抓屏 10.70 ms | 361 / 361 / raw 0, packet 0 | 2,900,815 B，12.025 s | 达到 30 目标；H.264 Constrained Baseline 1280×720 yuv420p |
| headless 全屏 2560×1440，30 fps，10 s | **26.77 fps**，抓屏 31.62 ms | 270 / 270 / 0, 0 | 2,711,369 B，10.043 s | 未达 30；与 1A 仅预览 27.3 fps 同量级 |
| headless 区域 640×480，60 fps，6 s | **53.89 fps**，抓屏 7.30 ms | 329 / 329 / 0, 0 | 538,146 B，6.086 s | 未达 60；letterbox 960×720 + 左右各 160 黑边 |
| GUI 录制（全屏 30 fps + 预览），9.88 s | 约 27.8–28.2 fps | 276 / 276 / 0, 0 | 3,218,079 B，9.818 s | 停止录制后预览继续；关闭窗口退出码 0；`--no-activate` + 窗口消息注入自测 |
| 打包版 headless 3 s（640×480，30 fps） | 30.03 fps | 91 / 91 / 0, 0 | 356,907 B，3.013 s | 独立包运行验证；GUI 启动/关闭正常 |

- 全部 FLV 经 ffprobe：FLV / h264 / Constrained Baseline / 1280×720 / yuv420p；包 PTS/DTS 单调不减、首帧 0；timeline clamps 0。
- 纯解码校验（rawvideo 到 NUL）全部 exit 0。
- 队列满/丢最旧策略由单测覆盖；headless/GUI 实测丢帧均为 0（未出现真实拥堵）。120 fps 编码路径未复测。

**已知限制/待办**：

- 全屏与 60 fps 目标未达到；120 fps 未在编码路径验证；音频/RTMP 未做。
- 默认输出路径选择应用数据目录，因为本机代理启动进程向 Videos/Downloads/Temp 写入被拒；普通用户启动权限可能不同，可浏览选择。
- 录制中关闭/失败时 trailer 为尽力而为；失败有明确日志，但未做磁盘满注入测试。
- 真实鼠标手测（录制按钮、默认路径、浏览选目录、录制中停止预览/关窗口、Qt Creator 1B 运行）待你完成，见 [phase-1b.md](acceptance/phase-1b.md) §8。

## 7. MediaMTX 集成（阶段 2）

- 版本：`v1.23.0`（阶段 2 引入，当前未安装）。
- 职责：RTMP/RTSP 接入、路径管理、RTSP 读取、WHEP、HLS、API、可选录制开关。**不是自研。**
- 规划配置：RTMP 1935、RTSP 8554、HLS 8888、WebRTC/WHEP 8889、API 9997；`paths.all_others` 或受限正则路径；HLS/WebRTC 的 CORS 按观看页同源/跨源实测结果调整；Docker 下配置 WebRTC 的 ICE/UDP 可达性。
- 录制：只使用 MediaMTX 自带配置开关（P2），不做自研录制/回放 UI。
- 阶段 2 先验证“原路径 WHEP 是否只有视频/是否失败”，再验证 `webrtc_<id>` 的 H.264+Opus。

## 8. 转码边车设计（阶段 2 规划）

- 配置：`MEDIAMTX_API_URL`、`MEDIAMTX_RTSP_URL`、`FFMPEG_BIN`、轮询间隔（初定 1 s）；全部走环境变量，路径由 `room_<id>` 推导为 `webrtc_<id>`。
- 发现：轮询 `/v3/paths/list`，筛选 `ready=true` 且名称匹配 `^room_[A-Za-z0-9_-]{1,32}$` 的路径；排除 `webrtc_*`。
- 每个房间最多一个 FFmpeg 进程；状态机：`Idle → Starting → Running → Backoff/Stopped`。启动失败/异常退出按指数退避重试并记录原因；源路径下线后终止子进程、清理状态；进程退出时回收所有子进程。
- 计划命令（**待阶段 2 手工验证后再固化**）：

```text
ffmpeg -nostdin -hide_banner -loglevel warning \
  -rtsp_transport tcp -i rtsp://mediamtx:8554/room_<id> \
  -map 0:v:0 -map 0:a:0? \
  -c:v copy -c:a libopus -ar 48000 -ac 2 -b:a 96k -application lowdelay \
  -f rtsp -rtsp_transport tcp rtsp://mediamtx:8554/webrtc_<id>
```

- 只做音频转码，不做视频重编码；如果源没有音频或编码失败，记录并跳过/重试，不能把“仅视频”说成“音频已补齐”。
- 降级顺序：RTSP 重发布（首选，FFmpeg 7.1.1 即可）→ FFmpeg 8+ WHIP 输出重发布（需额外版本）→ 原路径 WHEP 仅视频 + HLS 提供 AAC（明确标注降级）。
- 运维：结构化日志（房间、PID、事件、重试次数、退出码）；优雅退出用 context + `exec.CommandContext`/显式 Kill 并 Wait。

## 9. 信令、房间与会话（阶段 3 规划）

### 9.1 设计约束

- Go 标准库 + `gorilla/websocket`，无 Gin/GORM/Redis/PostgreSQL；内存 map 保存设备、Token、房间与会话；进程重启即清空。
- 目标代码 500–800 行，按 `main.go` + 少量内部文件组织，每行可解释。
- 信令服务同时托管 `web-viewer/` 静态文件，不引入 React/Node 运行时。

### 9.2 计划中的协议（阶段 3 开始前冻结字段）

- `POST /api/register`：设备名/类型 → `deviceId`、短期 `token`、`expiresAt`。Token 初始 TTL 2 h，随机不可猜，仅存内存；注册接口本身不再鉴权（演示边界，文档注明）。
- `GET /ws`：连接后第一帧 `auth` 携带 token；服务端校验，失败关闭；成功后可发 `heartbeat`、`join_room`、`leave_room`、指令请求；服务端推送 `room_state`、`command`、`command_ack`、`device_offline` 等事件。
- 心跳：客户端每 5 s 发一次；服务端 1 s 扫描，超过 15 s 未收到则判定离线并广播；正常关闭连接立即触发离线处理。
- 房间：host 执行 `join_room(roomId)` 成为推流方；viewer 加入后收到 `room_state` 与媒体地址。房间记录 host 设备、viewer 集合、在线状态。host 离开/超时广播离线；空房间清理。
- 指令：已鉴权且属于该房间的 viewer 可请求 `start_stream` / `stop_stream`；服务端检查目标 host 在线后生成 `commandId` 转发给 host，host 回 `command_ack`，结果回传请求方/房间。若 host 离线或 Token 失效，返回错误。
- 媒体地址：信令按公开地址配置推导 `webrtc_<roomId>` 的 WHEP URL 与 `room_<roomId>` 的 HLS URL，随 `room_state` 下发。
- C++ 端用 `QTcpSocket` 自实现最小 RFC 6455 客户端（Qt WebSockets 未安装）；JSON 用 QtCore 的 `QJsonDocument`。这既是零依赖选择，也是可讲的网络基础。

### 9.3 鉴权边界（必须诚实说明）

- Token 保护：注册后的 WebSocket 鉴权、房间加入/指令请求；RTMP/RTSP/HLS/WHEP 媒体地址本身不受 Token 保护。
- 本地演示定位下，房间/路径名不应被当作秘密；生产化可以接 MediaMTX 的 HTTP auth 回调到信令服务，但这是后续扩展，当前 MVP 不做 RBAC、不做媒体面鉴权。
- 信令服务不做 TLS 终结；本地演示为 HTTP/WS，公网部署需反向代理/HTTPS，不在本期范围。

## 10. 观看端（阶段 2/3 规划）

- 纯静态 `index.html + app.js + styles.css + vendor/hls.min.js`，由信令在 `:8080/` 托管；无 React/构建链。
- 进入房间时优先 WHEP：`RTCPeerConnection` 只收视频/音频，向 `webrtc_<id>/whep` POST offer，建立 ICE 后播放；用户点击“开始观看”以满足浏览器音频自动播放策略。
- 失败/超时回退 hls.js，拉 `room_<id>/index.m3u8`；页面明确显示当前是 WebRTC 还是 HLS 回退。
- 显示房间号、host 在线状态、WebSocket 重连状态；host 离线/媒体中断时给出明确状态，不静默假死。
- `hls.js` 固定版本本地化，避免演示现场依赖 CDN。
- 阶段 2 先用固定房间号/参数验证媒体链路；阶段 3 再接信令。

## 11. 部署拓扑

- **采集端**：宿主机原生运行。原因：需要真实交互式桌面、屏幕像素和麦克风，容器内没有真实桌面/音频设备，调试也不方便。
- **服务端**：阶段 1–3 使用原生进程（MediaMTX/Go 等）验证；阶段 4 提供 Compose 编排 MediaMTX、边车、信令三个服务，观看页由信令托管。
- 本机当前 **未安装 Docker / WSL2**；阶段 4 若 Docker 可用则实测 Compose，否则原生启动脚本验证并明确标注 Compose 未在本机验证。
- Docker 下 WebRTC 的 UDP/ICE 可达性（8189/udp、`webrtcAdditionalHosts`）是阶段 4 的联调风险，必要时用原生 MediaMTX 做 WebRTC 验收。
- 端口映射建议只暴露演示必需端口；API 9997 默认只给本机/内部访问。

## 12. 失败与降级行为（对应 Q8）

| 事件 | 采集端 | 信令 | MediaMTX | 边车 | 观看页 |
|---|---|---|---|---|---|
| 采集端正常停止推流 | 停止编码/推流并记日志 | 房间状态变更 | 路径下线 | 杀 FFmpeg、清状态 | WHEP 失败后 HLS，或显示离线 |
| 采集端进程被杀/网络断（TCP 关闭可见） | 下次启动重新连接/注册 | WS 关闭立即判离线并广播 | RTMP 连接关闭，路径下线 | 发现源下线后停止转码 | 收到离线或媒体断开；回退/重试 |
| 半开连接（无 FIN/RST） | 客户端重连策略（阶段 4 加固） | 心跳 15 s 超时判离线 | 服务端按 RTMP 连接状态检测 | 源路径不再 ready 后停止 | 显示离线/回退 |
| 边车崩溃/FFmpeg 异常退出 | 不影响推流 | 不影响 | 派生路径下线 | 退避重试；日志记录 PID/退出码 | WHEP 失败→HLS（有 AAC，延迟更高） |
| MediaMTX 不可用 | RTMP 连接/写入失败，明确报错 | 控制面仍可运行 | — | 轮询失败重试 | WHEP/HLS 失败，提示离线 |
| Token 过期/信令重启 | WS 鉴权失败，重新注册/登录式重连（阶段 3/4） | 拒绝并关闭 | 不影响已建立媒体流 | 不受影响 | 重新获取 Token/加入失败提示 |

上表是**目标行为**；阶段 1A 验证了“本地预览 + 正常关闭”，阶段 1B 只验证了“本地 FLV 录制的停止/关闭冲刷、错误上报”，没有 RTMP/网络/信令/边车场景。表中其余行为在对应阶段实现并测试，测试记录写入 `docs/acceptance/`；不能把目标行为当成 1B 已验证。

## 13. 自研 / 集成边界

| 自研（我写的） | 集成（第三方/系统） |
|---|---|
| 采集线程调度、全屏/区域选择、预览最新帧槽、采样时间戳、有界队列与丢帧策略、PTS 时间轴、编码/封装线程编排与停机冲刷（1B 已实现）；1C 的音频队列与 RTMP 推流编排；最小 WS 客户端 | Qt 6 Widgets/Multimedia、FFmpeg 库（libavformat/libavcodec/libavutil/libswscale，**libx264 编码器、FLV 封装器**）、FFmpeg 原生 AAC 编码器（1C）、Windows GDI/Win32 API |
| Go 信令、Token 生命周期、心跳超时、房间/会话状态机、指令闭环、静态页托管 | Go 标准库、`gorilla/websocket` |
| Go 边车：状态发现、FFmpeg 进程生命周期、重试退避、路径映射、日志 | FFmpeg CLI、libopus、MediaMTX RTSP/API |
| 观看页 JS：WHEP 建连、HLS 回退、状态展示 | 浏览器 WebRTC 栈、hls.js |
| 配置、CMake、构建/打包/验收脚本、架构/面试/验收文档 | MediaMTX：RTMP/RTSP 接入、WHEP、HLS、录制开关 |

**一句话**：MediaMTX 是媒体服务器，不是自研；1B 的 H.264 编码/FLV 封装来自集成的 FFmpeg 库，自研的是采集、队列、PTS、线程/停机编排与录制交互；转码只发生在自研边车编排的 FFmpeg 进程里，视频不重编码；Token 只保护控制面。

## 14. 关键决策记录

| 决策 | 选择 | 理由 / 代价 |
|---|---|---|
| 采集实现 | Win32 GDI `BitBlt` 独立线程（Qt 只做 UI/预览） | 满足“独立采集线程”，不把采集原语交给 FFmpeg；代价是 Windows 专用。已由用户确认“按推荐来”。 |
| 帧率控制 | `steady_clock` 节拍 + 超时不补发；界面固定 30/60/120 三档 | 时间轴真实；仅预览：全屏 27.29 fps、区域 1000×700 30 fps→29.99、60→58.08、120→89.67；1B 加编码/本地录制：区域 30 fps→29.98，全屏 30→26.77，60 fps 目标→53.89（均未达全屏/60 目标）；界面/日志显示真实值。 |
| 视频编码集成 | FFmpeg 库 `libx264` + `libavformat` FLV；自研编排队列/PTS/线程/停机 | 不自研编码器；实际参数：Constrained Baseline、veryfast、zerolatency、B 帧 0、GOP 2 s、2500 kbps 目标、1280×720、黑边填充；实测可完整解码。 |
| 本地录制输出 | 先做 FLV 视频轨（1B），1C 再加 AAC + RTMP | 可离线验证编码/PTS/队列/冲刷与入口；不把“本地可播”说成 RTMP/MediaMTX 已通。 |
| 输出路径 | 默认应用数据目录；可浏览修改 | 本机代理进程向 Videos/Downloads/Temp 写入 Permission denied，应用数据目录/项目目录可写；代价是路径较隐蔽，界面显示路径并支持浏览。 |
| FFmpeg 运行时 | exe 同目录放完整 FFmpeg DLL，优先于 Qt 自带 avcodec | Qt 6.11 自带 avcodec-61.dll 无 libx264；不解决会启动即失败；构建/打包均显式复制。 |
| AAC→Opus 方案 | 边车 RTSP 拉原路径 → 视频 copy + 音频转 Opus → RTSP 发派生路径 | 文档支持、FFmpeg 7.1.1 即可；不依赖 WHIP/FFmpeg 8；未经实测前标注待验证。 |
| HLS 回退 | 观看页回退到原路径 `room_<id>` | HLS 保留 AAC 音频；代价是延迟高于 WHEP，需实测。 |
| 媒体路径 | 扁平 `room_<id>` / `webrtc_<id>` | 易推导、易过滤、防止边车自激；不在路径中放秘密。 |
| 观看页托管 | Go 信令静态托管 | 不增加第四个服务；阶段 2 可临时静态服务验证。 |
| 信令状态 | 全内存、单节点 | 满足 500–800 行、易讲清；重启丢状态，客户端重注册。 |
| 鉴权范围 | 控制面 Token；媒体面暂不鉴权 | MVP 边界明确；生产化可接 MediaMTX auth 回调。 |
| 录制/管理端 | 仅 MediaMTX 录制开关；无 React | P2 不做；不占用核心链路时间。 |
| 采集端部署 | 宿主机原生 | 需要桌面会话与麦克风；容器化留作 P2。 |
| 桌面操作辅助 | DSH PowerShell 截屏/键鼠做自测；Cua Driver 作为保留选项，不接 MCP | 不把电脑操作能力变成项目运行依赖；详见 [tooling.md](tooling.md)。 |

## 15. 当前状态与后续

- **已实现并实测**：阶段 1A（GDI 采集线程、全屏/区域采集、帧率目标、最新帧预览、区域遮罩代码、日志、独立打包、Qt Creator CMake 工程、构建/打包脚本）；阶段 1B（FFmpeg 库链接、H.264 编码、有界原始帧/包队列、真实时间轴 PTS、本地 FLV 录制、GUI 录制入口、headless 验收入口、队列/PTS 单测、0.2.0-stage1b 打包；待用户手测）。
- **下一步**：阶段 1C（麦克风采集 + AAC + 音视频队列/DTS 交错 + RTMP 推流 + 安装 Go/MediaMTX 做 ingest 验收）。
- **明确未实现**：音频采集/编码、RTMP 推流、MediaMTX 配置与运行、边车、信令、WHEP/HLS 观看页、Compose、延迟测量、自动重连。不得在 README/面试稿里当成已完成能力。1B 的“本地 FLV 可播放”不等于 RTMP/MediaMTX 已通。
- 验收记录：[phase-0](acceptance/phase-0.md)、[phase-1a](acceptance/phase-1a.md)、[phase-1b](acceptance/phase-1b.md)。
- 面试材料：[interview.md](interview.md)（阶段 1B 已更新）。

## 16. 关联文档

- [README](../README.md)（运行入口、边界、路线图）
- [capture-client/README.md](../capture-client/README.md)
- [signaling/README.md](../signaling/README.md)
- [transcoder-sidecar/README.md](../transcoder-sidecar/README.md)
- [web-viewer/README.md](../web-viewer/README.md)
- [deploy/README.md](../deploy/README.md)
- [tooling.md](tooling.md)（自测工具与 Cua Driver 保留选项）
