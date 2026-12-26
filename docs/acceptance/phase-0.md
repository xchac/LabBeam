# 阶段 0 验收记录：环境检查与计划确认

- 日期：2026-12-27
- 状态：**已确认，进入阶段 1A**
- 记录人：DSH（Lead） / 最终决策：项目所有者

## 1. 环境检查（实机）

| 项 | 实测结果 |
|---|---|
| OS / 硬件 | Windows x64 build 26300.10251（26H2）；Ryzen 5 5600（6C/12T）；15.9 GB 内存（检查时可用约 4.2 GB）；主屏 2560×1440；固件虚拟化已开启，Hypervisor 存在 |
| 构建链 | Qt 6.11.1 MinGW 64-bit 套件；MinGW GCC 13.1.0；Ninja 1.12.1；CMake 4.4.4（PATH）与 Qt 自带 3.30.5；Qt Creator 20.0.0 已配置 Kit `Desktop Qt 6.11.1 MinGW 64-bit` |
| Qt 模块 | Widgets / Gui / Multimedia / Network 可用；**Qt WebSockets 未安装** |
| FFmpeg | 7.1.1 full shared（Gyan）；开发头文件与 `.dll.a` 齐全；支持 libx264、原生 AAC、libopus、gdigrab、dshow；7.1.1 **没有 WHIP muxer** |
| Go | 未安装；查询时最新为 Go 1.27.5 |
| Docker / WSL | 均未安装；WSL 需要另行安装；Docker Desktop 安装需管理员权限，可能重启 |
| MediaMTX | 未安装；查询时最新为 v1.23.0（2026-12-21） |
| 浏览器 / 音频 | Edge 159.0.4402.78；系统有音频输入设备，实际采集未验证 |
| 仓库 | 空目录；`git init` 已执行（无提交）；本机全局 Git 身份已配置 |
| 显示缩放 | 96 DPI，Qt/Windows 均为 100%；`GetSystemMetrics` 2560×1440 |
| 网络 / 端口 | Python HTTPS 可访问外网；`git/curl` 的 `127.0.0.1:7892` 代理当前不可用；检查时 1935/8554/8888/8889/9997/8080/8189 均空闲 |

> CMake 配置时提示 `Could NOT find WrapVulkanHeaders`，阶段 1A 不依赖 Vulkan，不影响构建。

## 2. 已确认的决策

| 决策项 | 结论 |
|---|---|
| 采集实现 | 按推荐：**Win32 GDI BitBlt 独立采集线程**，Qt 只做 UI/区域遮罩/预览；不使用 FFmpeg gdigrab，也不把采集放 GUI 线程 |
| 项目节奏 | 按阶段/检查点推进；每阶段可运行、可验证、有验收记录；先做好项目框架与入口 |
| 运行入口 | 同时提供 **Qt Creator CMake 工程** 与 **独立打包 exe**；后续服务端提供一键启动脚本，Docker Compose 阶段 4 补 |
| 服务端起步 | 阶段 1–3 先用原生 MediaMTX/Go 验证；阶段 4 前再根据环境决定 Docker Desktop/WSL2；Compose 未实测就明确标注 |
| 音频来源 | 默认 **麦克风**（QtMultimedia QAudioSource）；系统回环音频不在当前范围 |
| 编码初值 | 720p、目标 30 fps、H.264 baseline/veryfast/zerolatency、初始 2500 kbps、GOP 2 s；AAC 48 kHz 立体声 128 kbps。均为待实测的初始参数 |
| 媒体路径 / 端口 | `room_<id>`（RTMP/HLS）与 `webrtc_<id>`（边车 RTSP 输出/WHEP）；信令+观看页 `:8080`；MediaMTX API `:9997` |
| 边车方案 | RTSP 拉原路径 → H.264 copy + AAC→Opus → RTSP 发布派生路径；先手工验证再写 Go 编排；不以 WHIP 为首选 |
| 鉴权范围 | Token 保护控制面（WS 鉴权、房间、指令）；媒体面暂不鉴权，明确写入文档；不做 RBAC |
| Cua Driver | **选中 Cua Driver / trycua/cua 作为后续桌面操作的可选方案；暂不安装、暂不接入 MCP，后续需要时再接**；当前自测继续用 DSH PowerShell 截屏/键鼠脚本 |
| 桌面操作定位 | 仅用于我自测和验收，不作为项目运行依赖或你的启动入口 |

## 3. 原始计划（摘要）

| 阶段 | 内容 |
|---|---|
| 0 | 环境检查、计划与边界确认（本记录） |
| 1A | 窗口 + 采集 + 预览 + 打包/Qt Creator 入口 |
| 1B | H.264 编码、有界队列、PTS、本地 FLV |
| 1C | AAC 音频、RTMP 推流、MediaMTX ingest |
| 2 | MediaMTX WHEP/HLS、转码边车、观看页、延迟测量 |
| 3 | Go 信令、C++/观看页接入、断线行为 |
| 4 | Docker Compose、README/架构/面试定稿、8 问自测 |

## 4. 待后续确认 / 未决事项

- 可用时间与节奏（标准 10 天 vs 压缩 5–6 天）：尚未提供，不影响 1A，但会影响后续排期。
- Docker Desktop / WSL2 是否安装：阶段 4 前决定；不安装则 Compose 标注未在本机验证。
- 延迟测量工具（手机慢动作 / 录屏逐帧）：Q7 数据需要，阶段 2 前确认；测不了就写“未测”。
- 端到端稳定性：阶段 1A 测试中发现本机 GamePP 覆盖层注入导致偶发崩溃，见 [phase-1a.md](phase-1a.md)；是否临时退出 GamePP 由你决定。

## 5. 相关文档

- [架构设计](../architecture.md)
- [工具与 Cua Driver 保留选项](../tooling.md)
- [阶段 1A 验收](phase-1a.md)
- [README](../../README.md)
