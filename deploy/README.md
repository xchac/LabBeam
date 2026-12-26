# deploy

部署编排目录：MediaMTX 配置、服务端 Dockerfile / Compose，以及本机原生启动的兜底方案。

> **当前状态：规划中（阶段 2 配置、阶段 4 Compose）。** 本机目前未安装 Docker / WSL2；阶段 1–3 用原生 MediaMTX 验证，Docker 可用后再补 Compose 实测。没有实测的交付会明确标注“未在本机验证”。

## 目标拓扑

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

## 端口与路径（初定，实现时以配置为准）

| 用途 | 地址 |
|---|---|
| RTMP ingest | `rtmp://127.0.0.1:1935/room_<id>` |
| RTSP | `rtsp://127.0.0.1:8554/...` |
| HLS 回退 | `http://127.0.0.1:8888/room_<id>/index.m3u8` |
| WHEP | `http://127.0.0.1:8889/webrtc_<id>/whep` |
| MediaMTX API | `http://127.0.0.1:9997/v3/paths/list` |
| 信令 + 观看页 | `http://127.0.0.1:8080/` |
| WebRTC 本地 UDP（Docker 时映射） | `8189/udp` |

## 采集端为什么不在容器里

采集需要本机交互式桌面、屏幕像素和音频输入设备；容器内没有真实桌面会话和麦克风。采集端默认在宿主机运行，Compose 只编排服务端组件。

## 什么时候补什么

- 阶段 2：先写 `mediamtx.yml`，用原生 MediaMTX 验证 RTMP/RTSP/WHEP/HLS 与边车路径。
- 阶段 4：写 `docker-compose.yml` 与两个 Go 服务 Dockerfile；Docker 可用则本机验证，不可用则明确标注 Compose 未实测，并保留原生启动脚本作为兜底。

## 关联文档

- 架构：[docs/architecture.md](../docs/architecture.md)
- 验收记录：[docs/acceptance/](../docs/acceptance/)
