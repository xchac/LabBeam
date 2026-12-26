# 阶段 1A 验收记录：采集 + 本地预览 + 独立入口

- 日期：2026-12-27（含当日 Qt Creator 配置与界面改进修订）
- 结论：**阶段 1A 通过**（用户已手测启动、启停、区域遮罩、帧率修改；Qt Creator 已完成配置并实测 Debug/Release 构建运行；界面已改为 30/60/120 下拉和指标卡片）。
- 范围：GDI 采集线程、全屏/区域采集、目标帧率、最新帧槽预览、区域遮罩、日志、Qt Creator 工程、独立打包入口、阶段 1A 界面改进。
- 不在范围：音频、H.264/AAC、FLV/RTMP、MediaMTX、边车、信令、WHEP/HLS、Compose、延迟测量。

![阶段 1A 界面（停止状态，30/60/120 下拉与指标卡片）](phase-1a-ui.png)

## 1. 本轮新增（2026-12-27 下午修订）

### 1.1 Qt Creator 项目配置

- 之前状态：Qt Creator 打开 `capture-client/CMakeLists.txt` 后左下角显示“未配置”；原因是没有选择 Kit 并点击 **Configure Project**。
- 处理：在 Qt Creator 的“项目 → 配置项目”页选择默认 Kit **Desktop Qt 6.11.1 MinGW 64-bit**（Debug/Release），点击 **Configure Project**。
- 结果：
  - 生成用户级配置 `capture-client/.qtcreator/CMakeLists.txt.user`（被 `.gitignore` 的 `*.user` 忽略，不提交）；
  - 生成构建目录 `capture-client/build/Desktop_Qt_6_11_1_MinGW_64_bit_Debug` 与 `..._Release`；
  - Qt Creator 左下角不再显示“未配置”，项目树出现 `LabBeamCapture` 构建目标；
  - 点击绿色 Run：Debug 构建并启动成功（02:55:25）；切换到 **Release** 配置后点击 Run，Release 构建并启动成功（02:56:46）；
  - 当前 Qt Creator 保持在 **Release** 构建配置，之后直接点 Run 即可重新构建并启动。
- 性能提示：
  - Debug 全屏 2560×1440、目标 30 fps：**12.69 fps / 平均抓屏 78.79 ms**（10.48 s）——未优化构建，仅适合调试；
  - Release（Qt Creator 构建、同样全屏 30 fps）：**29.14 fps / 平均抓屏 26.35 ms**（11.56 s，337 帧，失败 0）——演示与性能观察请用 Release。
- 注意：`.qtcreator` 与构建目录是本机配置；更换机器/克隆仓库后需要重新选择 Kit 并 Configure 一次。命令行构建仍用 `scripts/build-capture.ps1`（Ninja），不要和 Qt Creator 的构建目录混用。

### 1.2 界面改进

- 目标帧率从 QSpinBox（1–60）改为 **QComboBox 下拉**：`30 fps`（默认）、`60 fps`、`120 fps`；命令行 `--fps` 同步限定为 30/60/120，无效值回退 30。
- 页面重排与美化：
  - 顶部标题 + `阶段 1A · 本地预览` 徽标；
  - “采集设置”卡片：采集范围单选、框选按钮、区域标签、分隔线、目标帧率下拉、开始/停止按钮；
  - “实时预览”卡片：LIVE/IDLE 状态徽标、预览区、底部 7 个指标卡（状态、目标帧率、实测帧率、平均抓屏、已抓帧数、失败、分辨率）；
  - 停止后切换采集范围或帧率会清空上一次运行的实测数字，避免“120 fps 目标 + 旧的 60 fps 实测值”混在一起。
- 交互验证（最终 Release 构建）：
  - 下拉展开确认包含 30/60/120 三项，默认 30；
  - 通过真实鼠标点击选中 60 fps 并开始 → 日志 `Preview started: target=60 fps region=0,0 1000x700`；
  - 通过下拉键盘选择 120 fps 并开始 → 日志 `Preview started: target=120 fps region=0,0 1000x700`；
  - 截图检查布局、指标卡、状态徽标与日志路径。

### 1.3 新界面下的实测数据（目标帧率 60/120）

测试条件：`--region 0,0,1000,700`，Windows 交互式桌面，Release 构建（命令行构建），同时有其他桌面程序运行；仅本地预览，无编码/推流。

| 场景 | 时长 | 帧数 | 平均实测 fps | 平均抓屏 | 失败 | 目标 |
|---|---|---|---|---|---|---|
| 区域 1000×700，下拉选 60 fps | 9.09 s | 528 | **58.08 fps** | 8.46 ms/帧 | 0 | 60 |
| 区域 1000×700，下拉选 120 fps | 25.82 s | 2315 | **89.67 fps** | 9.97 ms/帧 | 0 | 120 |

说明：120 fps 目标下本机实测约 89.7 fps（GDI 抓屏 + 拷贝 + 预览，且同时有 Qt Creator/浏览器等程序），没有达到 120；指标卡与日志显示真实值，不把目标值当实测值。需要稳定 30/60 fps 时可先用 1000×700 区域；全屏 2560×1440 目前约 27–29 fps。

## 2. 原有基础验收（保留）

### 2.1 环境

| 项 | 值 |
|---|---|
| 桌面 | 2560×1440，100% 缩放（96 DPI，Qt `devicePixelRatio=1.0`），交互式会话 |
| 构建链 | Qt 6.11.1 MinGW 64-bit；GCC 13.1.0；Qt Creator 20.0.0；Ninja 1.12.1；CMake 3.30.5 |
| 测试负载 | 同时开启 DSH、Edge、抖音等桌面程序；非空载微基准 |
| 第三方注入 | 本机 GamePP 覆盖层（`GPP64.dll`）曾导致自动化启动崩溃，见 §5 |

### 2.2 构建与打包

```powershell
pwsh -NoProfile -File scripts/build-capture.ps1
pwsh -NoProfile -File scripts/package-capture.ps1
```

- Release 构建成功，无编译警告；`LabBeamCapture.exe` 为 WIN32 GUI 程序。
- 打包：`windeployqt` + MinGW 运行库（libgcc_s_seh-1、libstdc++-6、libwinpthread-1）部署成功。
- 产物：
  - `dist/LabBeamCapture-0.1.0-stage1a/`（约 60.2 MB，含 Qt 平台插件、启动脚本、README.txt）
  - `dist/LabBeamCapture-0.1.0-stage1a.zip`：25,541,986 bytes
  - SHA256（当前最终包）：
    - `LabBeamCapture.exe`：`EBBCCBCAB5CE2159362032E8B31D4F51CC7E033C40DE169288746B5200B8A3EF`
    - zip：`E98D39B0CF831264B0E121149E5A07EB4A29F372AEAA172A14F06821B97F7586`

### 2.3 功能与真实数据

| 场景 | 结果 |
|---|---|
| 用户手测：双击启动包、停止/开始、区域遮罩拖拽、修改帧率 | **通过**（2026-12-27 02:45–02:46 日志可见 30 fps 区域抓屏、60 fps 区域抓屏、正常停止等记录） |
| 全屏 2560×1440，目标 30 fps，93.27 s（旧构建，同采集代码） | 2545 帧，失败 0；平均 27.29 fps；平均抓屏 30.99 ms/帧 |
| 区域 1000×700，目标 30 fps，23.14 s | 694 帧，失败 0；平均 29.99 fps；平均抓屏 10.35 ms/帧 |
| 打包版直接启动并运行 33.38 s | 937 帧，失败 0；平均 28.07 fps；平均抓屏 30.48 ms/帧；正常退出码 0 |
| 区域 1000×700，60 fps 下拉（见 §1.3） | 528 帧，平均 58.08 fps，失败 0 |
| 区域 1000×700，120 fps 下拉（见 §1.3） | 2315 帧，平均 89.67 fps，失败 0 |
| Qt Creator Release 运行（全屏 30 fps，11.56 s） | 337 帧，平均 29.14 fps，失败 0 |
| 正常关闭 | 多次 WM_CLOSE 后记录 `Preview stopped`、`exiting with code 0` |

- 日志路径：`C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log`（界面右下角显示实际路径）。
- 日志字段：`target`、`measured_avg_fps`、`capture_ms_avg`、`frames`、`attempts`、`failures`、`size`、`elapsed`。

## 3. 验收清单（最终）

- [x] 用户手测：启动包、停止/开始、区域遮罩选择、修改帧率均正常。
- [x] Qt Creator：已选择 Kit 并 Configure；Debug/Release 均可构建并运行；当前留在 Release 配置。
- [x] GDI 采集线程、主屏全屏/区域、最新帧槽、真实统计、日志、独立打包。
- [x] 区域采集结果正确（`--region 100,100,1000,700`、`0,0,1000,700`）。
- [x] 帧率下拉 30/60/120，默认 30；60/120 已在区域模式实测。
- [x] 停止后切换帧率/采集范围清空旧实测值。
- [x] 正常关闭时回收线程、退出码 0。
- [x] 文档更新（README、architecture、interview、acceptance）。
- [ ] 高 DPI（125%/150%）实测：未做（本机 100%）。
- [ ] 全屏 60/120 fps 达到目标：不做承诺；本机全屏 GDI 抓屏约 30 fps 上限，实测值以界面为准。
- [ ] 音频/H.264/AAC/RTMP/MediaMTX/边车/信令/WHEP/HLS/Compose：后续阶段。

## 4. 未做 / 安全边界

- 多实例限制未做；重复启动会各自抓屏、共用同一日志文件。
- 锁屏、RDP 断开时无法抓屏；错误路径会提示。
- 媒体面 Token 鉴权、录制、多屏、系统回环音频、Compose 验证均未做。
- 演示/性能观察请使用 Release 构建；Debug 全屏约 12.7 fps。

## 5. 环境异常记录：GamePP 覆盖层导致偶发崩溃

- 自动化测试期间曾出现：启动 1–2 秒后窗口消失，应用日志停在 `Preview started`，没有正常停止记录。
- 证据：
  - Windows Application Error（2026-12-27 02:39:31）：`LabBeamCapture.exe`，异常 `0xc0000005`，**出错模块 `GPP64.dll`**；另一条为 `ntdll.dll`；WER 1001 有对应记录。
  - 部分启动的 stderr 出现 `GAMEPP-IPC-OVERLAY` 的 `CreateSemaphore`/`CreateFileMapping` 失败日志。
  - 无注入错误时程序稳定运行 93.27 s / 33.38 s / 23.14 s；用户手测与 Qt Creator 的 Release 运行也正常。
- 判断：第三方 GamePP（游戏加加）覆盖层注入 `GPP64.dll` 导致部分启动崩溃，属于本机环境冲突；不是 Qt/采集逻辑在我们的代码中触发的异常。
- 处理：运行/演示 LabBeam 前先退出 GamePP 或关闭其覆盖层；若仍闪退，提供 `capture.log` 与 Windows 事件日志时间点继续定位。`capture-client/README.md` 和打包内 README.txt 已写明。

## 6. 用户手测结果记录

- 2026-12-27：用户反馈前四项手测通过（双击启动/预览、停止与开始、区域选择/Esc、修改帧率），并已在 Qt Creator 中打开项目；Qt Creator 当时显示未配置（本轮已解决）。
- 用户测试日志（节选）：`Region selected: local=0,35 1017x750`；30 fps 区域运行约 30.02 fps；60 fps 区域运行约 55.83 fps；正常停止。

## 7. 下一步（阶段 1B）

1. 在采集线程与编码线程之间加入有界原始帧队列（丢最旧策略、计数）；视频编码 → 封装队列；
2. 接入 FFmpeg 库（libavformat/libavcodec/libavutil/libswscale/libswresample），实现 H.264 编码（初始 baseline/veryfast/zerolatency/2500 kbps/2 s GOP）与本地 FLV；
3. PTS 使用 `CaptureFrame::capturedAt` 的真实时间轴；用 ffprobe/ffplay 验收后再接 RTMP；
4. 补队列/PTS 单测，更新 `phase-1b.md`、README、架构和面试稿；继续保留 Release 构建与打包入口。
