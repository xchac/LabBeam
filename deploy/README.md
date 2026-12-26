# deploy

部署编排目录：MediaMTX 配置、服务端 Dockerfile / Compose，以及本机原生启动的兜底方案。

> **当前状态（2026-12-27）：阶段 1C 的本机 MediaMTX 原生集成已实测通过（RTMP ingest、RTSP 回读、API）。** HLS 回退 / WHEP 观看链路属于阶段 2，尚未验收；阶段 4 的 Docker Compose 尚未编写/实测（本机未安装 Docker / WSL2）。Go 1.27.5 已装到 `.tools/go` 供阶段 2/3 使用，1C 采集端运行并不依赖 Go。

## 本机 MediaMTX（阶段 1C 已安装并实测）

- 版本：**v1.23.0**（Windows amd64），位置 `.tools/mediamtx-v1.23.0/mediamtx.exe`（git 忽略，不在仓库里）。
- 最小配置：[`deploy/mediamtx/mediamtx.yml`](mediamtx/mediamtx.yml)。
- 启动/停止（后台进程，日志写入 `.tools/logs/`）：

```powershell
pwsh -File scripts/run-mediamtx.ps1          # 启动
pwsh -File scripts/run-mediamtx.ps1 -Stop    # 停止
```

- 当前配置端口：

| 用途 | 地址 | 1C 验证 |
|---|---|---|
| RTMP ingest | `rtmp://127.0.0.1:1935/room_<id>` | **已实测**：客户端 headless 推流，MediaMTX path ready，tracks = H264 + MPEG-4 Audio |
| RTSP 回读 | `rtsp://127.0.0.1:8554/room_<id>` | **已实测**：`ffprobe` 在推流期间读出 H.264 Constrained Baseline + AAC LC 48 kHz stereo |
| API | `http://127.0.0.1:9997/v3/paths/list` | **已实测**：推流时 `room_labbeam_test` ready=true，停止后 items=0 |
| HLS | `http://127.0.0.1:8888/room_<id>/index.m3u8` | 配置已启用；**阶段 2 验收**，尚未作为 1C 证据 |
| WebRTC/WHEP | `http://127.0.0.1:8889/...` | 配置已启用；**阶段 2 验收**（需要边车 AAC→Opus） |
| WebRTC UDP | `8189/udp` | 阶段 2/4 |
| SRT / MoQ | 未启用 | 与本期无关；避免额外端口/证书 |

- 认证边界（本地演示）：`mediamtx.yml` 里匿名用户可 publish/read/playback；API 只允许 localhost；**不是生产鉴权**。信令 Token 在阶段 3 才接入，且只保护控制面，媒体 URL 不带 Token。
- 已验证配置不启用 MoQ/SRT，因此不会在仓库根目录生成 `auto.crt`/`auto.key`；`.gitignore` 仍保留这两个生成文件的忽略项。
- 安装包校验：MediaMTX zip SHA-256 `4bd2a2d5347c9644faa1479aacfb6bd7d376870f4b27a60de829ac8d3c5a1534`（来自官方 `checksums.sha256`，已核对）；Go zip SHA-256 `d32fac0b088b92c35df5c230fd5e8a71f3b68c5196c5c53dd349cbcb989e1847`（来自 go.dev 官方 JSON，已核对）。

> MediaMTX 是集成的媒体服务器，不是自研代码；它的 RTSP/WHEP/HLS 协议实现不应当成 LabBeam 的工作量。LabBeam 自研的是采集端音频/视频管线、RTMP 输出编排、后续边车/信令/页面与验收脚本。

## 目标拓扑（阶段 4 完成态）

```text
宿主机（采集端必须在这里）                 Docker Compose 或原生进程
┌──────────────────────────┐              ┌──────────────────────────────┐
│ capture-client           │  RTMP 1935   │ MediaMTX v1.23.0（集成）      │
│ GDI 采集/H264/AAC/推流   │ ───────────> │ 路径: room_<id>              │
│ 本地预览/信令 WS         │              │ HLS 8888 / WHEP 8889 / API 9997│
└──────────────────────────┘              └───────┬───────────────▲──────┘
                                                  │ RTSP 8554     │ RTSP publish
                                                  v               │
                                          ┌───────────────────────┴──────┐
                                          │ transcoder-sidecar（自研编排）│
                                          │ FFmpeg: H264 copy, AAC→Opus  │
                                          └──────────────────────────────┘
                                                  │ control WS/HTTP
                                                  v
                                          ┌──────────────────────────────┐
                                          │ signaling（Go，:8080）       │
                                          │ 观看页静态托管 + 控制面       │
                                          └──────────────────────────────┘
```

## 采集端为什么不在容器里

采集需要本机交互式桌面、屏幕像素和音频输入设备；容器内没有真实桌面会话和麦克风。采集端默认在宿主机运行，Compose 只编排服务端组件。

## 后续阶段

- 阶段 2：先验证原路径 HLS/WHEP 行为与边车 RTSP 重发布（AAC→Opus），再扩展本配置（CORS、录制开关、Docker 网络/ICE 可达性）。
- 阶段 3：Go 信令 + 观看页 + 控制面鉴权边界。
- 阶段 4：`docker-compose.yml` 与两个 Go 服务 Dockerfile；Docker 可用则本机验证，不可用则明确标注 Compose 未实测，并保留原生启动脚本作为兜底。

## 关联文档

- 架构：[docs/architecture.md](../docs/architecture.md)
- 阶段 1C 验收：[docs/acceptance/phase-1c.md](../docs/acceptance/phase-1c.md)
- 验收记录目录：[docs/acceptance/](../docs/acceptance/)
