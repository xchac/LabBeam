# LabBeam 架构设计

> 更新：2026-12-27。**当前已实现到阶段 1D（1A 采集/预览 + 1B H.264/本地 FLV + 1C 音频/RTMP/MediaMTX ingest + 1D Argus 风格多页工作台、性能页全部指标排序、真实日志/输出历史）**。文中带“规划/待阶段 X”的内容是目标设计，不是已交付能力；完成并实测后会逐项改成“已实现”，并同步到 `README.md` 与 `docs/acceptance/`。

## 1. 项目定位

LabBeam 是一条“采集端 → 媒体服务器 → 浏览器”的屏幕流媒体链路：

- **自研**：C++/Qt 采集推流客户端、Go 信令服务、Go 转码边车编排、静态观看页逻辑、部署/验收脚本与文档。
- **集成**：MediaMTX（媒体服务器）、Qt（UI/音频采集）、FFmpeg（编解码/封装/协议库与 CLI）、libx264/AAC/Opus、`gorilla/websocket`、浏览器 WebRTC、hls.js、Windows GDI。

设计优先级：**可讲清 > 功能多；每层边界清楚；每个结论有命令/日志支撑；没有实测的数据不写成结论。**

## 2. 目标总览

```mermaid
flowchart LR
  subgraph HOST["宿主机 · 交互式桌面（采集端必须在宿主机运行）"]
    C["capture-client（自研编排）<br/>C++17 · Qt 6 · GDI 采集线程 · QtMultimedia 麦克风<br/>已实现：1A 预览 + 1B H.264→本地 FLV<br/>1C：AAC + 音视频交错 + RTMP 推流<br/>1D：多页工作台 / 性能排序 / 日志 / 输出历史"]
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

> 当前进度：`capture-client` 的 1A/1B/1C/1D 已真实可运行（采集、预览、H.264+AAC、有界队列、PTS、本地 FLV、RTMP 推流；1D 多页工作台、性能页 12 项全部指标与自定义排序、日志尾随、输出历史、关于页）；MediaMTX v1.23.0 已安装并在本机实测 RTMP ingest / RTSP 回读 / API；HLS 与 WHEP 仍属阶段 2，边车、信令、观看页为后续阶段。自研/集成边界：**H.264 用 FFmpeg libx264、AAC 用 FFmpeg 原生编码器、FLV/RTMP 用 libavformat、麦克风采集用 QtMultimedia；自研的是采集/队列/PTS/音视频交错/编码-封装线程编排、停机冲刷、录制与推流交互、多页界面与性能排序、日志/输出数据层及验收工具**。

## 3. 数据流

### 3.1 推流与观看主链路（目标）

1. `capture-client` 采集主屏或选定区域，本地预览；阶段 1B 已实现 H.264 本地 FLV，阶段 1C **已实现**麦克风 AAC、音视频按 DTS 交错，并可选择写本地 FLV 或通过 RTMP 推到 MediaMTX 的 `room_<id>`（`rtmp://127.0.0.1:1935/room_<id>`）。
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

参考：[MediaMTX RTSP clients](https://mediamtx.org/docs/publish/rtsp-clients)、[MediaMTX WebRTC forwarding codec table](https://mediamtx.org/docs/forward/webrtc)、[MediaMTX discussion #1723](https://github.com/bluenviron/mediamtx/discussions/1723)。**此链路尚未在本机验证**：1C 只验证了原始 `room_<id>` 的 RTMP ingest 与 RTSP 回读（H.264+AAC）；AAC→Opus 的边车/派生路径/WHEP 仍未验证，阶段 2 第一步先用手工 FFmpeg 命令验证，再写编排。

### 3.3 控制流（阶段 3 规划）

- HTTP：注册/取 Token、访问静态观看页。
- WebSocket：鉴权、心跳、房间加入/离开、指令与事件。
- Token 仅保护控制面；媒体地址未做鉴权，详见 §9。

## 4. 组件职责

| 组件 | 状态 | 职责 | 不负责 |
|---|---|---|---|
| `capture-client` | **1A/1B/1C/1D 已实现** | 屏幕采集、预览、H.264+AAC 编码、音视频按 DTS 交错、本地 FLV、RTMP 推流、PTS 时间轴、有界队列、录制/推流状态与冲刷；1D 多页工作台（采集/性能/输出/日志/关于）、固定 4 卡、性能页全部指标与拖拽/按钮排序、滑动动画、日志尾随、输出历史；阶段 3 加控制面 WS 客户端 | 不做媒体服务器，不做 WebRTC/HLS |
| MediaMTX | **1C 已安装 v1.23.0 并验证 RTMP ingest / RTSP 回读 / API**；HLS/WHEP 阶段 2 验收 | RTMP/RTSP 接入、路径管理、RTSP 转发、WHEP、HLS、可选录制开关 | 不做转码、不做信令/房间/鉴权 |
| `transcoder-sidecar` | 阶段 2 规划 | 轮询 MediaMTX API、发现源路径、拉起/回收 FFmpeg、重试退避、日志 | 不重编码视频，不做媒体分发 |
| `signaling` | 阶段 3 规划 | 注册、Token、心跳、在线状态、房间/会话、指令、静态观看页托管 | 不转发媒体、不做媒体鉴权、不做持久化业务数据 |
| `web-viewer` | 阶段 2/3 规划 | WHEP 优先、HLS 回退、房间状态、指令入口 | 不做转码，不自己实现播放器协议栈 |
| 部署/脚本/文档 | 1A/1B 构建/打包脚本；**1C 增加 MediaMTX 配置与启停脚本**；**1D 增加多页界面、数据层、排序/日志/输出验收与 0.4.0-stage1d 包**；阶段 4 补 Compose | 可重复构建、启动、验收记录、面试材料 | 不把未验证的 Compose 说成已验证 |

## 5. 端口、路径与命名

| 用途 | 约定 | 状态 |
|---|---|---|
| 本地 FLV 录制 | 默认 `AppLocalDataLocation\recordings\labbeam-<timestamp>.flv`（本机 `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\`），可在界面浏览修改 | **1B/1C 已实现**（1C 含 AAC 音轨） |
| RTMP ingest | `rtmp://127.0.0.1:1935/room_<roomId>` | **1C 已实测**（MediaMTX path ready，H264 + AAC；停推后下线） |
| RTSP | `rtsp://127.0.0.1:8554/room_<roomId>`、`rtsp://127.0.0.1:8554/webrtc_<roomId>` | 原路径回读 **1C 已实测**（ffprobe 读出 H.264+AAC）；派生路径 `webrtc_<id>` 阶段 2 |
| HLS 回退 | `http://127.0.0.1:8888/room_<roomId>/index.m3u8` | 配置已启用；阶段 2 验收 |
| WHEP | `http://127.0.0.1:8889/webrtc_<roomId>/whep` | 配置已启用；阶段 2 验收（依赖边车） |
| MediaMTX API | `http://127.0.0.1:9997/v3/paths/list` | **1C 已实测**（推流时 ready=true，停推后 items=0） |
| 信令 + 观看页 | `http://127.0.0.1:8080/` | 阶段 3 |
| WebRTC 本地 UDP | `8189/udp`（Docker 时需映射） | 阶段 4 |
| 日志（采集端） | `QStandardPaths::AppLocalDataLocation`；本机实测在 `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log`，界面页脚/日志页显示实际路径 | 1A 已实现；1D 日志页尾随展示 |
| 界面配置 | 同目录 `ui.ini`；1D 只保存性能页顺序 `ui/performanceOrder`（旧 `ui/metricCards` 读取时清理） | 1C 曾存卡片选择；1D 改为性能排序持久化 |
| 输出历史 | 同目录 `output-history.json`（最多 80 条；UTC ISO；QSaveFile 原子写） | 1D 已实现；旧“进行中”加载为“异常中断”并自动写回 |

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

### 6.2 线程与有界队列（1B 视频 + 1C 音频/RTMP 已实现）

```mermaid
flowchart LR
  GUI["GUI 线程<br/>预览/按钮/指标卡"] --- SLOT["LatestFrameSlot<br/>单槽最新帧（1A）"]
  CT["采集线程<br/>GDI + 采样时间戳（1B）"] --> SLOT
  CT --> QRAW["视频原始帧队列<br/>有界 8 帧 · 满丢最旧（1B）"]
  QRAW --> VE["视频编码线程<br/>sws_scale → YUV420P + libx264（1B）"]
  VE --> QV["视频包队列<br/>有界 32 包 · 满丢最旧（1B）"]
  AT["音频线程（std::thread）<br/>PCM 累积 → AAC（1C）"] --> QA["音频包队列 有界 32 包<br/>满：等 20 ms 后丢最旧（1C）"]
  MIC["Qt 音频线程<br/>QAudioSource callback（1C）"] --> PCM["PCM 块队列<br/>有界 64 · 丢最旧（1C）"]
  PCM --> AT
  QV --> MUX["封装/推流线程<br/>按较小 DTS 写包（1C）<br/>本地 FLV / RTMP"]
  QA --> MUX
```

**视频/本地 FLV（1B 已实现）**：

- **采集**：保留 1A 采集线程；每帧除写入 `LatestFrameSlot` 外，通过线程安全的 `FramePipelineHub` 交给当前录制/推流管线；未输出时 hub 为空，不产生队列开销。`CaptureFrame::capturedAt` 取采样起点。
- **视频原始帧队列**：容量 8；满时丢弃最旧帧并计数；生产者 `submitFrame()` 不阻塞。
- **视频编码线程**：`libswscale` 转 YUV420P 并等比缩放到 1280×720、居中补黑边（1000×700 → 1028×720，左右各 126）；`libx264` 实际参数：Constrained Baseline、preset `veryfast`、tune `zerolatency`、B 帧 0、GOP 2 s（30 fps 时 60）、目标 2500 kbps、`AV_CODEC_FLAG_GLOBAL_HEADER`。
- **视频包队列**：容量 32；满时丢最旧并计数；编码线程把 `AVPacket` 推入，封装线程消费。
- **错误处理**：打开输出/写头/`sws_getContext`/send_frame/receive_packet/写包/trailer 失败均记录 FFmpeg 错误文本并置 failed；GUI 每 200 ms 检查并在失败时收尾、展示错误、保留预览；headless 以非零退出码结束。

**音频与 RTMP（1C 已实现，2026-12-27 实测）**：

- **麦克风采集**：QtMultimedia `QAudioSource` 的 callback 模式，系统默认输入，协商 48 kHz / 立体声 / Int16；回调运行在 Qt 音频线程，只做 PCM 拷贝与 **PCM 块队列**（容量 64，满则丢最旧并计数）的入队，不阻塞、不做编码。设备不支持该格式或 `QAudioSource` 启动失败时：记录 `audioError`、**自动降级为仅视频**，不阻断视频录制/推流。1C 没有使用 `libswresample`：格式在采集端协商为 48 kHz/立体声/Int16，AAC 输入直接由 PCM 转 `FLTP`；若要兼容非 48k 设备，这是后续可扩展点。
- **AAC 编码线程**：专门的 `std::thread` 从 PCM 块队列取数据（不占用 GUI 或 Qt 音频线程），聚合成 1024 样本帧，把 Int16 交织样本转换为 planar float，交给 FFmpeg 原生 AAC（128 kbps、48 kHz、立体声、`AV_CODEC_FLAG_GLOBAL_HEADER`）。音频 `AVFrame::pts`/包 PTS 用累计样本数，流时间基 `1/48000`。结束时补零最后不足一帧、flush 编码器。
- **音频包队列**：容量 32（约 0.68 s）；编码线程入队用 `pushWaitThenDropOldest`——先等最多 20 ms，仍满则丢最旧包并计数；不由采集回调或 GUI 线程等待。
- **音频电平**：在每个 PCM 块上计算 int16 峰值的绝对值（0..1）写入 `MediaPipelineStats.audioLevel`，供界面电平表/音频卡使用；本机实测麦克风近乎静音（见下），未伪造波形。
- **共享 A/V epoch**：先启动 `QAudioSource`，再建立 `epoch`（`QAudioSource::start()` 在本机曾阻塞约 300 ms；若先设 epoch，音频会凭空早于视频约 0.3 s）。视频 PTS = `capturedAt - epoch`（`timestampSince`，1 ms 基）；音频首帧 PTS = 0 样本 + 累计样本数（`1/48000` 基）。音频禁用/失败时，视频回退到 1B 规则：首个采样帧 PTS=0。共享 epoch 是 1C 修复音画起点的关键，实测视频首 PTS≈0.023 s、音频首 PTS=0.0 s。
- **封装/推流线程**：独占 `AVFormatContext`；在本地 FLV 模式下单视频时 `av_interleaved_write_frame` 写包，1C 双流时先 `peek` 视频/音频包队列，用 `av_compare_ts` 比较 DTS，较小者先写并 `av_packet_rescale_ts` 到各自流时间基；B 帧关闭保证 DTS=PTS。封装目标由 `MediaPipelineConfig.outputUrl` 决定：本地 `.flv` 路径或 `rtmp(s)://` URL（`flv` muxer + libavformat RTMP 协议）。音频/视频流时间基分别为 `1/48000`、`1/1000`，FLV muxer 统一写 1 ms 时间戳。队列都关闭且排空后写 trailer、关闭文件/RTMP、释放。
- **停机顺序（1C）**：摘 hub（停止接收新帧）→ close 原始帧队列 → 停 `QAudioSource`（停止回调）→ close PCM 块队列 → 音频编码线程排空/flush AAC 并关音频包队列 → 视频编码线程排空/flush x264 并关视频包队列 → mux 线程排空双队列、写 trailer → join 三个线程。停止预览/关闭窗口先执行同一路径再停采集；headless 模式先停采集再关管线。
- **RTMP 失败/重连边界**：连接/打开失败在 start 阶段返回错误（GUI InfoBar / headless 非零退出）；推流中断写入失败会置 failed 并停管线。**没有实现自动重连、退避、重送 FLV 头/SPS/PPS**，也没有对“MediaMTX 中途重启”做恢复测试；这些是阶段 3/4 的范围。连接拒绝在本机约 5 s 后失败。
- **已实测（详见 `docs/acceptance/phase-1c.md`）**：本地 10 s 音视频 FLV（302 视频帧/473 AAC 包，1,684,116 B，H.264 Constrained Baseline 1280×720 + AAC LC 48 kHz stereo；视频/音频解码均 exit 0）；RTMP 12 s 推流至 `room_labbeam_test`，MediaMTX path ready、tracks=H264+MPEG-4 Audio，RTSP `ffprobe` 读出 H.264+AAC；停推后 path 下线；`--no-audio` 仅视频路径也通过。麦克风实测：设备 `麦克风 (KZ Acoustics M2)`，48 kHz/2ch/Int16 被支持；录制期间电平很低（10 s 本地 FLV 的 volumedetect：mean≈-75 dB、max≈-40 dB），AAC 包存在但当时的房间/麦克风输入近乎静音，**听感音画同步仍需你做有效人声测试**。

### 6.3 PTS 与时间戳（1B 视频 + 1C 音频已实现）

- 采集端用 `steady_clock` 记录每帧 `capturedAt`。**1B 起在采样起点（`frameStart`）取值**；1A 曾取像素拷贝完成时刻。抓屏耗时仍按完成时刻统计，不再叠加进 PTS。
- **视频**：1B 视频禁用音频时，`FrameTimeline` 以首帧采样为 0；1C 音频启用时使用管线共享 `epoch`（在麦克风启动成功后建立），首帧视频 PTS 可为小的正偏移（实测 0.023 s）。`FrameTimeline` 对重复/回退时间戳钳制为上一帧 +1 ms 并计数；视频流 `time_base=1/1000`，编码器 PTS 直接使用毫秒值；FLV 流时间基 1/1000。
- **音频（1C 已实现）**：音频流 `time_base = 1/48000`；AAC 帧 PTS = 已编码样本数（首帧 0，实测 21–22 ms 间隔），同一起始 epoch 下的视频/音频包在 mux 线程按较小 DTS 写入，FLV muxer 换算为 1 ms 时间戳。1C 实测本地 10 s 文件：视频首 PTS 0.023 s、末 PTS 10.063 s；音频首 PTS 0.0 s、末 PTS 10.069 s；文件时长 10.090 s；PTS/DTS 单调不减，时间轴钳制 0。
- 为什么不按“帧序号 / 帧率”：采集会因调度或负载丢帧；用真实时间戳时时间轴保留缺口，音画不会因编码变慢而整体漂移。1A 的“跳过节拍不补发”就是为这个时间轴服务。
- **1B 实测**（音频关闭时）：30 fps 区域 PTS 间隔最小/平均/最大 10.0/33.4/62.0 ms；全屏 26.0/37.3/59.0 ms；60 fps 区域 5.0/18.5/35.0 ms；首帧 PTS=0。因为使用真实采样时间，输出为 VFR；`ffprobe` 的 `r_frame_rate`/`avg_frame_rate` 是估值，不是目标帧率承诺。
- **验收注意**：对 VFR 文件执行 `ffmpeg -i file -f null -`，null muxer 可能打印重复 DTS 提示；纯解码验证用 `-f rawvideo -pix_fmt yuv420p -y NUL`（视频）与 `-f s16le -ac 2 -ar 48000 -y NUL`（音频），已通过。AAC 存在编码器 priming/帧边界，音画时长在几十毫秒内的差异需结合播放器行为看；1C 没有静音环境之外的同步数据，别把本机 PTS 差值当成“端到端 lip-sync 验收”。

### 6.4 阶段 1B 已实现与实测（2026-12-27）

> 以下为 1B 时点记录；1C 已把管线扩展为音视频并通过 RTMP 推流（见 §6.5），类名 `VideoPipeline` 已改为 `MediaPipeline`。

**实现清单**：

- FFmpeg 7.1.1 共享开发包链接（avformat/avcodec/avutil/swscale）+ 运行时 DLL 随 exe/包分发；CMake 自动发现 + 干净 PATH 回退验证。
- `BoundedQueue<T>`（drop-oldest、close 后耗尽、阻塞 pop、计数）与 `FrameTimeline`（真实间隔/钳制）纯 C++ 单测。
- `VideoPipeline`（1C 已更名/扩展为 `MediaPipeline`）：采集→原始帧队列→sws_scale/x264→包队列→FLV；独立编码/封装线程；停止时冲刷编码器并写 trailer；FFmpeg 错误文本、队列丢帧/写出统计。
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
- 真实鼠标手测（录制按钮、默认路径、浏览选目录、录制中停止预览/关窗口、Qt Creator 1B 运行）当时留给你完成，见 [phase-1b.md](acceptance/phase-1b.md) §8；1C 手测清单见 phase-1c。

### 6.5 阶段 1C 已实现与实测（2026-12-27，后端）

**实现清单**：

- `AudioCapture`：QtMultimedia `QAudioSource` callback 模式，默认输入，48 kHz/立体声/Int16；不支持/失败时 `audioError` + 视频继续。
- 音频编码线程：PCM 块队列（64，丢最旧）→ AAC（FFmpeg 原生，128 kbps）→ 音频包队列（32，等 20 ms 后丢最旧）；`audioLevel` 峰值统计。
- `MediaPipeline`：音频/视频共享 epoch；mux 线程 `peek` + `av_compare_ts` 选较小 DTS；本地 FLV 与 RTMP 双目标（`outputUrl` + `isRtmpOutputUrl`）。
- headless：`--rtmp <room|url>`、音频默认开、`--no-audio`；RTMP 成功不依赖本地文件大小，退出码/日志带 `mode=rtmp`；本地模式验证文件大小。
- 媒体工具：MediaMTX v1.23.0 安装到 `.tools/`；最小配置 `deploy/mediamtx/mediamtx.yml`；启动/停止脚本 `scripts/run-mediamtx.ps1`。
- 版本：CMake 工程/应用版本在 1C 打包时升级为 `0.3.0`（旧 1B 包仍保留）。

**后端实测数据（Release，非承诺）**：

| 场景 | 结果 |
|---|---|
| 本地音视频 FLV：区域 1000×700，30 fps，10 s，音频默认开 | 视频 302 帧 / 音频 473 包 / 总写出 775 包；raw/packet/pcm 丢帧 0；文件 1,684,116 B，时长 10.090 s；视频首 PTS 0.023 s、末 10.063 s；音频首 PTS 0.0 s、末 10.069 s；PTS/DTS 单调、钳制 0；H.264 Constrained Baseline 1280×720 + AAC LC 48 kHz stereo；视频 rawvideo 解码、音频 s16le 解码均 exit 0 |
| RTMP：`--headless --rtmp labbeam_test`，1000×700，30 fps，12 s | 客户端 exit 0；361 视频帧、566 音频包、总写出 927 包，丢帧 0；推流中 MediaMTX API：`room_labbeam_test` ready=true、tracks=`H264,MPEG-4 Audio`；RTSP `ffprobe` 读出 H.264 Constrained Baseline 1280×720 + AAC LC 48 kHz stereo；停止后 path 下线、API items=0 |
| RTMP 短测：`labbeam_test2`，640×480，30 fps，6 s（更新配置后） | exit 0；182 帧、286 音频包、总写出 468 包，丢帧 0；API ready=true；RTSP 读出 h264 + aac 48 kHz stereo；MediaMTX 日志 `is publishing to path`、`closed: stream unpublished` |
| 仅视频：`--no-audio` 本地 4 s，640×480，30 fps | exit 0；121 帧/121 包；FLV 271,648 B、时长 4.008 s；只有 H.264 视频轨 |
| RTMP 连接拒绝（错误端口 19399） | 约 5 s 后 start 失败、headless exit 1；错误信息明确提示检查 MediaMTX；**无自动重连** |
| 工具安装 | MediaMTX v1.23.0（zip SHA-256 与官方 checksums 匹配）、Go 1.27.5（zip SHA-256 与 go.dev 官方 JSON 匹配）安装到 `.tools/` |
| 麦克风 | 默认输入 `麦克风 (KZ Acoustics M2)`，preferred 48k/2ch/Float，48k/2ch/Int16 支持；2.5 s 探针收到 248 次回调 / 238,080 样本；录制电平很低（volumedetect mean≈-75 dB、max≈-40.3 dB），AAC 轨存在但环境/输入近乎静音 |

**1C 未做/边界**：

- 无自动重连/退避、无中途服务端重启恢复、无抖动缓冲/延迟测量；RTMP 连接拒绝在 start 阶段报错。
- 音频固定 48 kHz/立体声/Int16；不支持非 48k 设备时的自动重采样（会降级为仅视频并给出 `audioError`）。
- 音频/视频队列实测未满、未出现丢帧；满队列策略由单测覆盖，未做人为拥塞注入。
- 听感唇音同步未有效验证（测试时麦克风近乎静音）；结构上 PTS 已对齐，需用户用可听人声复测。
- HLS/WHEP 观看链路、边车、信令仍为后续阶段；1C 的 MediaMTX 验证范围仅 RTMP ingest、RTSP 回读、API。

### 6.6 界面与数据层（1C 单页 → 1D 多页工作台）

- **1C 旧界面**：单页控制台 = 顶部火花线指标带（默认 4 卡、自选 1–8 张、QSettings/INI 持久化）+ 左预览舞台 + 右控制栏 + InfoBar。1C 验收与旧截图保留在 `phase-1c.md`；卡片自选已在 1D 取消（见下）。
- **1D 参考 Argus 信息架构**（用户提供截图，仅作布局/交互参考，不复制品牌/代码）：顶部页面标签 + 内容页 + 底部状态栏；设置/关于/日志等按域拆页；采集页固定 4 张核心指标卡；性能页 = 左侧对象列表 + 右侧大图。保留原生窗口框架，未做 frameless；默认 1320×900、最小 1120×760。
- **页面与组件**（`src/ui/` 新增 9 对：`apptabbar`、`segmentedcontrol`、`capturepage`、`performanceobjectlist`、`performancechart`、`performancepage`、`logspage`、`outputspage`、`aboutpage`；删除 `cardpicker`）：
  - **采集**：固定 4 卡（实测帧率、输出码率、抓屏耗时、丢帧），无自定义/隐藏；预览 + 画面/输出/控制；1C 全部行为保留。
  - **性能**：左侧 **12 项全部指标**（11 项真实 + 队列深度“后续”空态）；每行图标/标题/当前值/mini sparkline/拖拽手柄；选中高亮垂直滑动；右侧 60s 大图（网格/坐标/目标线/图例/空态）、概览/详情、窗口统计、口径说明；分辨率 Aspect 占位、目标帧率标尺占位；无数据“—”，停止后“上次”；不造 0/不估算。
  - **输出**：`output-history.json` 中的真实本地/RTMP 会话；摘要、筛选、进行中实时刷新、打开文件/文件夹、复制路径/地址；RTMP `fileBytes=0`；不删除输出文件；加载时旧“进行中”变“异常中断”并写回。
  - **日志**：用 `LogTailReader` 尾随真实 `capture.log`（最近 400 行 + 约 400ms 增量）；级别筛选/搜索/自动跟随/重新加载/打开文件/文件夹/清空视图（只清显示）；最大 2000 条；不修改日志文件。
  - **关于**：版本 0.4.0、自研/集成边界、环境、路径、常用命令。
  - **全局**：AppTabBar 下划线 `QPropertyAnimation` 水平滑动（约 200ms）；全局 LIVE/IDLE、录制/推流胶囊、全局「停止输出」；InfoBar；底部状态栏；页面切换时采集/预览/输出继续。
- **性能排序**：每行拖拽手柄（⋮⋮）+ 列表上方「上移 / 下移 / 置顶 / 恢复默认」+ `Alt+↑/↓/Home`；顺序归一化（去未知/重复、补缺失）、写 `ui.ini` 的 `ui/performanceOrder`、重启保留；选中项按 id 跟随；拖拽/切换时高亮用 `QPropertyAnimation`（OutCubic，约 240ms）垂直滑动；每次变更写 `Performance order: ...` 日志。
- **数据层**（仅 QtCore）：`src/logtail.*`（日志行解析/级别/无效行/半行/截断/尾随）与 `src/outputhistory.*`（输出会话、容量 80、最新在前、UTC ISO、QSaveFile 原子写、损坏容错、异常中断恢复）。`tests/test_state.cpp` 覆盖；UI 指标/排序逻辑在 `tests/test_metrics.cpp`；核心队列/PTS 在 `tests/test_core.cpp`。Lead 修复了 `OutputHistoryStore::load()` 的自动写回与 Windows 读句柄关闭问题，并修正测试中的时区断言；`state_tests` 通过，CTest 3/3。
- **截图与限制**：最终构建未取得干净的“采集页实时预览+指标”图（受控品牌源置顶被拒；含桌面的中间图删除，未交付）；交付采集页为安全空态图，性能/日志/输出页为真实数据；动画 GIF 由切换前/中间帧/落位三张真实截图合成。详见 [phase-1d.md](acceptance/phase-1d.md)。

## 7. MediaMTX 集成（1C 已接入；阶段 2 扩展）

- 版本：**v1.23.0**（已安装到 `.tools/mediamtx-v1.23.0`）；本地配置：[`deploy/mediamtx/mediamtx.yml`](../deploy/mediamtx/mediamtx.yml)；启停脚本：[`scripts/run-mediamtx.ps1`](../scripts/run-mediamtx.ps1)。**不是自研。**
- 职责：RTMP/RTSP 接入、路径管理、RTSP 读取、WHEP、HLS、API、可选录制开关。
- **1C 已实测**：RTMP ingest `room_<id>`、RTSP 回读、API `/v3/paths/list`、推流上线/下线状态；配置中 HLS:8888、WebRTC:8889 已启用但**未作为 1C 验收证据**。HLS/WHEP、边车、录制与 CORS/ICE 细节在阶段 2 验收。
- 1C 配置的本地演示边界：匿名可 publish/read/playback；API 仅 localhost；无生产鉴权；Token 属阶段 3 控制面且媒体 URL 不带 Token。
- 阶段 2 先验证“原路径 WHEP 是否只有视频/是否失败”，再验证 `webrtc_<id>` 的 H.264+Opus；然后扩展 CORS/ICE/录制等配置。
- 录制：只使用 MediaMTX 自带配置开关（阶段 2），不做自研录制/回放 UI。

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

上表是**目标行为**；阶段 1A 验证了“本地预览 + 正常关闭”，1B 验证了“本地 FLV 录制停止/关闭冲刷、错误上报”，1C 进一步验证了“本地音视频 FLV、RTMP 推流上线、停推后 MediaMTX 下线、连接拒绝时明确报错”。1C **没有**验证：推流中途 MediaMTX 崩溃/重启、半开连接、自动重连、边车/信令/观看页联动——这些仍按目标行为在阶段 2–4 实现并测试。测试记录写入 `docs/acceptance/`；不能把目标行为当成 1C 已验证。

## 13. 自研 / 集成边界

| 自研（我写的） | 集成（第三方/系统） |
|---|---|
| 采集线程调度、全屏/区域选择、预览最新帧槽、采样时间戳、有界队列与丢帧策略、PTS 时间轴、音视频编码/封装线程编排与停机冲刷、按 DTS 交错、RTMP/本地双输出、录制与推流状态机、1D 多页工作台/性能排序与滑动动画/日志尾随/输出历史/关于页（1C/1D 已实现）；最小 WS 客户端 | Qt 6 Widgets/Multimedia、FFmpeg 库（libavformat/libavcodec/libavutil/libswscale，**libx264 编码器、AAC 编码器、FLV 封装器、RTMP 协议**）、Windows GDI/Win32 API |
| Go 信令、Token 生命周期、心跳超时、房间/会话状态机、指令闭环、静态页托管 | Go 标准库、`gorilla/websocket` |
| Go 边车：状态发现、FFmpeg 进程生命周期、重试退避、路径映射、日志 | FFmpeg CLI、libopus、MediaMTX RTSP/API |
| 观看页 JS：WHEP 建连、HLS 回退、状态展示 | 浏览器 WebRTC 栈、hls.js |
| 配置、CMake、构建/打包/验收脚本、架构/面试/验收文档 | MediaMTX：RTMP/RTSP 接入、WHEP、HLS、录制开关 |

**一句话**：MediaMTX 是媒体服务器，不是自研；H.264/AAC 编码与 FLV/RTMP 封装传输来自集成的 FFmpeg 库，自研的是采集、队列、PTS、音视频交错、线程/停机编排、录制/推流交互、多页界面与性能排序、日志/输出数据层和验收工具；转码只发生在自研边车编排的 FFmpeg 进程里，视频不重编码；Token 只保护控制面。

## 14. 关键决策记录

| 决策 | 选择 | 理由 / 代价 |
|---|---|---|
| 采集实现 | Win32 GDI `BitBlt` 独立线程（Qt 只做 UI/预览） | 满足“独立采集线程”，不把采集原语交给 FFmpeg；代价是 Windows 专用。已由用户确认“按推荐来”。 |
| 帧率控制 | `steady_clock` 节拍 + 超时不补发；界面固定 30/60/120 三档 | 时间轴真实；仅预览：全屏 27.29 fps、区域 1000×700 30 fps→29.99、60→58.08、120→89.67；1B 加编码/本地录制：区域 30 fps→29.98，全屏 30→26.77，60 fps 目标→53.89（均未达全屏/60 目标）；界面/日志显示真实值。 |
| 视频编码集成 | FFmpeg 库 `libx264` + `libavformat` FLV；自研编排队列/PTS/线程/停机 | 不自研编码器；实际参数：Constrained Baseline、veryfast、zerolatency、B 帧 0、GOP 2 s、2500 kbps 目标、1280×720、黑边填充；实测可完整解码。 |
| 本地录制输出 | 1B 先做 FLV 视频轨；1C 加 AAC 与本地/RTMP 互斥输出 | 可离线验证编码/PTS/队列/冲刷与入口；1C 再验证 RTMP/MediaMTX ingest；不把“本地可播”说成 RTMP/MediaMTX 已通。 |
| 音频采集/编码 | QtMultimedia `QAudioSource` callback 模式，48 kHz/立体声/Int16 → FFmpeg 原生 AAC 128 kbps | 不自研音频采集/编码器；设备格式不满足或启动失败自动降级为仅视频并报 `audioError`。代价：暂不支持非 48k 设备的自动重采样、未做热插拔/中途设备切换。 |
| 音频队列策略 | PCM 块 64（丢最旧）；AAC 包 32（先等 20 ms，仍满丢最旧） | 音频回调绝不阻塞；短等可吸收瞬时 mux 抖动；仍满时丢最旧并计数，丢包会有可闻缺口，须在日志/指标中暴露。 |
| A/V epoch | 先启动麦克风，再建立共享 epoch；音频首帧 PTS=0，视频 PTS=capturedAt-epoch | 本机 `QAudioSource::start()` 阻塞约 300 ms；若先设 epoch，视频会晚 0.3 s（结构上错位）。修复后实测视频首 PTS 0.023 s、音频 0.0 s。音频禁用时保持 1B 首帧 0。 |
| 输出目标 | 本地 FLV 与 RTMP 互斥二选一（UI 分段 + `outputUrl` 前缀） | 简单清晰；不支持同一会话同时落盘和推流。未来若需要可加双目标，当前不做。 |
| RTMP 失败处理 | 连接/打开失败在 start 报错并退出/InfoBar；写入失败置 failed 并停管线；不自动重连 | 1C 范围明确；实测错误端口约 5 s 报错；中途断流/自动重连/退避/重送序列头留到阶段 3/4。 |
| MediaMTX 本机配置 | 最小 `deploy/mediamtx/mediamtx.yml` + `.tools/mediamtx-v1.23.0` + 启停脚本；API 仅 localhost；匿名 publish/read | 本地演示可快速复现；非生产鉴权。HLS/WHEP 配置已开但阶段 2 验收；不启用 SRT/MoQ，避免额外端口/证书。 |
| 界面重设计（1C） | 顶部火花线指标带 + 左预览舞台 / 右控制栏；默认 4 卡、最多 8 卡，自选并 QSettings 持久化；错误用内联 InfoBar；音频/输出目标同屏 | 指标优先、默认简洁、可自选；不引入 QML/Web/第三方 UI 库。代价：自绘控件较多、可访问性与高 DPI 需逐项验证；QMessageBox 改 InfoBar 后错误不再模态。1D 已用多页工作台取代该方案。 |
| 1D 多页工作台 | 参考 Argus：原生窗口 + 顶部标签（采集/性能/输出/日志/关于）+ 内容页 + 底部状态栏；拆分为 `apptabbar`/页面组件；保留 1320×900、最小 1120×760 | 按域拆分内容、降低单页密度；页面切换时采集/输出继续；不写 frameless 以避免窗口/缩放风险。代价：页面状态需由 MainWindow 统一协调。 |
| 1D 主页面固定 4 卡 + 性能页全部指标 | 用户确认：采集页固定实测帧率/输出码率/抓屏耗时/丢帧，去掉自定义入口；性能页左列表展示全部 12 项（11 真实 + 队列空态） | 主页面保持简洁固定；自定义能力转移为性能页排序；队列深度后端未暴露则以“后续”空态占位，不估算；代价：12 项在 1320×900 下需滚动。 |
| 1D 性能排序 | 每行拖拽手柄 + 上移/下移/置顶/恢复默认 + Alt 快捷键；顺序写 `ui.ini` 的 `ui/performanceOrder`，默认=目录顺序；选中按 id 跟随 | 同时满足“拖拽”和“按钮”两种操作习惯；归一化丢弃未知/重复并补齐缺失；排序只改展示不改采样；代价：拖拽视口外自动滚动等边界未逐一自动化。 |
| 1D 滑动动画 | 顶部标签下划线 `indicatorPos` + 性能页高亮 `indicatorY`，`QPropertyAnimation` OutCubic（约 200ms/240ms）；快速切换从当前位置续接 | 明确反馈当前位置与目标；未实现“减少动态效果”系统偏好读取，动画时长可后续配置。 |
| 1D 日志页 | 读真实 `capture.log`（不另建内存日志源）；启动加载最近 400 行 + 约 400ms 尾随；最大 2000 条；只读文件 | 日志文件是单一事实源，重启后仍可看历史；不改日志系统；代价：轮询与解析半行/截断需处理，已由 `LogTailReader`/state_tests 覆盖。 |
| 1D 输出历史 | 新增 `OutputHistoryStore`（JSON + QSaveFile，容量 80）；`begin/update/finish` 由 MainWindow 调用；begin/finish 后保存；旧“进行中”加载成“异常中断”并写回 | 输出历史跨重启可见、失败/中断可追溯；RTMP 不以文件大小判成功；代价：仅内存/JSON，不是数据库；测试会话交付前清理。 |
| 1D 测试分层 | 3 个 CTest 目标：core（队列/PTS）、ui_logic（指标/排序/持久化）、state（日志/输出历史）；界面交互由 UI 子 agent 冒烟+截图 | 纯逻辑可自动验证；QtWidgets 动画/拖拽用中间帧与合成鼠标验证；不把所有鼠标交互自动化；代价：部分按钮/快捷键交用户手测。 |
| 提交粒度 | 1B 事后拆为 6 个原子提交；1C/1D 继续按功能拆分；所有提交信息中文 | 回应“不要一次性提交全部功能”；每个新提交尽量可独立理解/构建；旧英文信息已用 filter-branch 重写，树内容不变。 |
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

- **已实现并实测**：
  - 阶段 1A：GDI 采集线程、全屏/区域采集、帧率目标、最新帧预览、区域遮罩、日志、独立打包、Qt Creator CMake 工程。
  - 阶段 1B：FFmpeg 库链接、H.264 编码、有界原始帧/包队列、真实时间轴 PTS、本地 FLV 录制、headless 验收、队列/PTS 单测。已验证音频关闭路径与 0.2.0-stage1b 包。
  - 阶段 1C（后端实测 + 旧界面）：QtMultimedia 麦克风采集、FFmpeg AAC、音视频队列/DTS 交错、共享 epoch、本地音视频 FLV、RTMP 推流、MediaMTX v1.23.0 ingest/RTSP/API 实测、`--rtmp`/`--no-audio`、错误路径；旧单页界面的指标带/预览/控制栏/自选卡片（详见 [phase-1c](acceptance/phase-1c.md)，界面已被 1D 取代）。
  - 阶段 1D（界面 + 数据层）：按 Argus 参考拆为 5 页工作台；采集页固定 4 卡；性能页 12 项全部指标 + 拖拽/按钮排序 + 持久化 + 滑动动画；日志页真实尾随；输出页真实历史（JSON 持久化/异常中断）；关于页；`logtail`/`outputhistory` 数据层与 `state_tests`；CTest 3/3；0.4.0-stage1d 独立包与包内回归（详见 [phase-1d](acceptance/phase-1d.md)）。Lead 接手修复了数据层测试/自动写回问题；UI 页面自测由子 agent 完成，Lead 复跑构建/测试/回归/打包。
- **下一步**：阶段 2（MediaMTX 原路径 HLS/WHEP 验证、边车 AAC→Opus、RTSP 派生路径、观看页、延迟测量）。Go 1.27.5 已安装到 `.tools/go` 备用。
- **明确未实现**：自动重连/退避、推流中途恢复、边车、信令、观看页、HLS/WHEP 验收、Docker Compose、端到端延迟测量。不得在 README/面试稿里当成已完成能力。1C/1D 的“RTMP ingest 成功”不等于观看端已通。1D UI 的拖拽视口外自动滚动、Alt 快捷键、部分按钮逐项手测也未完成；最终构建没有干净的采集页实时截图（安全空态图替代）。
- 验收记录：[phase-0](acceptance/phase-0.md)、[phase-1a](acceptance/phase-1a.md)、[phase-1b](acceptance/phase-1b.md)、[phase-1c](acceptance/phase-1c.md)、[phase-1d](acceptance/phase-1d.md)。
- 面试材料：[interview.md](interview.md)（阶段 1D 已更新）。

## 16. 关联文档

- [README](../README.md)（运行入口、边界、路线图）
- [capture-client/README.md](../capture-client/README.md)
- [signaling/README.md](../signaling/README.md)
- [transcoder-sidecar/README.md](../transcoder-sidecar/README.md)
- [web-viewer/README.md](../web-viewer/README.md)
- [deploy/README.md](../deploy/README.md)
- [tooling.md](tooling.md)（自测工具与 Cua Driver 保留选项）
