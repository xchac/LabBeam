# transcoder-sidecar

自研 Go 编排的 FFmpeg 转码边车：监听 MediaMTX 路径状态，自动完成 **AAC → Opus**，把带音频的 WebRTC 版本发布到派生路径。

> **当前状态：规划中（阶段 2）。** 先会用一条手工 FFmpeg 命令验证 RTSP 方案，再写编排；未验证前不把方案写成“已完成”。

## 为什么需要边车

RTMP/FLV 的音频是 AAC；MediaMTX 的 WebRTC/WHEP 音频只支持 Opus / G722 / G711，且 MediaMTX 本身不做 AAC→Opus 转码。

处理方式（不把 Opus 硬塞回 RTMP）：

```text
采集端 --RTMP(H264+AAC)--> MediaMTX room_<id>
                                 |
                                 | RTSP pull
                                 v
                        sidecar: FFmpeg
                        -c:v copy（视频不重编码）
                        -c:a libopus -ar 48000 -ac 2 -b:a 96k
                                 |
                                 | RTSP publish
                                 v
                         MediaMTX webrtc_<id>  --WHEP--> 浏览器
```

- 带音频的 WebRTC 看 `webrtc_<id>`；
- HLS 回退看原路径 `room_<id>`，音频仍为 AAC；
- MediaMTX 负责媒体接入、协议转换和分发；转码只发生在自研边车编排的 FFmpeg 进程中。

## 计划中的实现

- 轮询 MediaMTX API `/v3/paths/list`，只关注 `room_<id>`，排除 `webrtc_<id>`，避免自激。
- 每个源路径只拉起一个 FFmpeg 子进程；源下线后退出并清理；异常退出按指数退避重试并打日志。
- 路径名白名单/正则校验，使用参数数组启动进程，不拼 shell 字符串。
- 配置通过环境变量：MediaMTX API/RTSP 地址、轮询间隔、FFmpeg 路径、Opus 码率。
- 退出时向子进程发送终止信号，避免僵尸进程。

## 降级顺序（阶段 2 验证后按实记录）

1. RTSP 重新发布（本方案，官方文档支持）：FFmpeg 7.1.1 即可。
2. 若失败：FFmpeg 8+ 的 WHIP 输出重新发布，需要额外安装/镜像版本。
3. 再不行：原路径 WHEP 仅视频 + HLS 提供 AAC，明确标注“音频未进入 WebRTC”。

## 关联文档

- 架构与失败行为：[docs/architecture.md](../docs/architecture.md)
- 计划与验收：[README.md](../README.md)
