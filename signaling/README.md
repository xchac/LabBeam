# signaling

Go WebSocket 信令服务：设备注册、短期 Token、心跳保活、在线状态、房间/会话、开始/停止推流指令，以及 `web-viewer/` 静态页面托管。

> **当前状态：规划中（阶段 3）。** 目录先占位，避免后续接口和路径命名跑偏。实现时只看 Go 标准库 + `gorilla/websocket`，不引入 Gin/GORM/Redis/PostgreSQL。

## 计划中的职责

- `POST /api/register`：设备注册，返回 `deviceId`、短期 `token`（初定 2 小时，内存存储）。
- `GET /ws`：鉴权后的控制通道；心跳、房间加入/离开、指令下发与确认、设备离线事件。
- 房间：采集端作为 host 加入 `room_<roomId>`，观看端按房间号加入并获取 WHEP / HLS 地址。
- 控制面 Token 鉴权：注册、WebSocket 鉴权、房间操作、开始/停止指令。
- 静态托管：`web-viewer/` 由信令服务在 `:8080` 提供。

## 明确不做

- 不转发媒体流，不替代 MediaMTX，不做录制或 HLS 切片。
- 不做 RBAC、多租户、持久化数据库；进程重启后在线状态/房间/Token 丢失，客户端重新注册。
- 媒体面（RTMP/HLS/WHEP 地址）暂不鉴权，这是本地演示的边界，会在 README 与面试稿中明确标注。

## 关联文档

- 架构与端口/路径命名：[docs/architecture.md](../docs/architecture.md)
- 阶段计划：[README.md](../README.md)
