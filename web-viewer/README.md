# web-viewer

静态观看页：原生 WebRTC（WHEP）优先，失败时回退 HLS（hls.js）。无 React、无构建链，后续由 `signaling` 在 `:8080/` 托管。

> **当前状态：规划中（阶段 2/3）。** 目录先占位；`hls.js` 计划固定版本后放到 `vendor/`，不依赖 CDN。

## 计划中的行为

1. 采集端 host 加入房间后，观看页按房间号（`?room=...`）加入同一房间。
2. 先尝试 WHEP：`http://<media-host>:8889/webrtc_<room>/whep`，带音频观看。
3. WHEP 失败/超时：切 HLS：`http://<media-host>:8888/room_<room>/index.m3u8`，页面明确显示当前处于“WebRTC”还是“HLS 回退”。
4. 房间 host 离线或媒体流结束：显示离线/重试状态；需要用户点击“开始观看”以满足浏览器音频自动播放策略。
5. 阶段 3 接入信令：注册 viewer Token、WebSocket 加入房间、接收 host 在线状态/指令结果；阶段 2 先用硬编码房间参数验证媒体链路。

## 关联文档

- 路径与端口：[docs/architecture.md](../docs/architecture.md)
- 8 个面试问题（Q1/Q6/Q7/Q8）：[docs/interview.md](../docs/interview.md)
