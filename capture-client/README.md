# capture-client

C++17 + Qt 6 Widgets 采集推流端。**当前实现阶段 1A：主屏全屏/区域采集 + 本地实时预览 + 日志 + 独立打包入口 + Qt Creator 工程配置。** H.264/AAC 编码、FLV/RTMP 推流、音频与信令接入尚未实现。

界面：卡片式布局，帧率为 **30 / 60 / 120 fps 下拉**（默认 30），下方 7 个实时指标卡（状态、目标、实测、平均抓屏、已抓帧、失败、分辨率）；LIVE/IDLE 徽标；切换采集范围/帧率后会清空上一次运行数据。截图见 [docs/acceptance/phase-1a-ui.png](../docs/acceptance/phase-1a-ui.png)。

## 阶段 1A 功能

- Win32 GDI `CreateDIBSection + BitBlt` 抓屏，独立采集线程；不占用 GUI 线程做抓屏。
- 主屏全屏或物理像素区域；区域遮罩拖拽选择，Esc 取消；`--region` 可直接指定区域。
- 目标帧率下拉 30 / 60 / 120 fps（默认 30）；节拍用 `steady_clock`，抓屏超时后跳过节拍、不补发。
- 预览使用最新帧槽（`LatestFrameSlot`），GUI 慢不会阻塞采集；只做预览，没有编码/推流。
- 日志文件 + 1 Hz 真实统计；界面右下角显示日志路径。
- 独立打包：`windeployqt` + MinGW 运行库；双击 `启动采集预览.cmd` 或 `LabBeamCapture.exe` 即可运行。

## 运行

### 直接运行打包版

```text
dist\LabBeamCapture-0.1.0-stage1a\启动采集预览.cmd
```

或双击同目录的 `LabBeamCapture.exe`。启动后自动开始预览；窗口关闭时停止采集线程、写日志并退出。

### Qt Creator（开发）

本机已配置完成并实测（2026-12-27）：项目已选择 Kit，Debug/Release 构建目录均生成，Qt Creator 当前保持 **Release** 配置，直接点运行（Ctrl+R）即可重新构建并启动。

- 建议使用 **Release**：Debug 全屏约 12.7 fps，Release 全屏约 29 fps（同机实测）。
- 换机器/重新克隆后首次配置：
  1. 打开 `capture-client/CMakeLists.txt`；
  2. 选择 Kit：**Desktop Qt 6.11.1 MinGW 64-bit**；
  3. 底部切到“项目”模式，在“配置项目”页确认 Debug/Release 构建目录并点击 **Configure Project**；
  4. 左下角切到 Release，点击运行。
- 配置保存在 `capture-client/.qtcreator/CMakeLists.txt.user`（git 忽略）；构建目录为 `capture-client/build/Desktop_Qt_6_11_1_MinGW_64_bit_*`。
- Qt Creator 的 Kit 使用 MinGW Makefiles；命令行脚本使用 Ninja，两者构建目录不要共用。

### 命令行构建

```powershell
pwsh -File scripts/build-capture.ps1
pwsh -File scripts/package-capture.ps1
```

构建脚本默认使用：

- Qt: `C:\Qt\6.11.1\mingw_64`
- MinGW: `C:\Qt\Tools\mingw1310_64\bin`
- Ninja: `C:\Qt\Tools\Ninja`
- CMake: `C:\Qt\Tools\CMake_64\bin\cmake.exe`

换机器时用 `-QtRoot`、`-MingwBin`、`-NinjaDir`、`-CMakeExe` 覆盖；Qt Creator 里由 Kit 提供路径，不依赖脚本中的默认值。

## 命令行参数

```text
LabBeamCapture.exe [--fps 30|60|120] [--region x,y,w,h] [--no-autostart]
```

| 参数 | 说明 |
|---|---|
| `--fps N` | 目标帧率只能为 30、60、120 之一，默认 30；非法值记录警告并回退 30（与下拉选项一致） |
| `--region x,y,w,h` | 主屏物理像素采集区域；区域宽高至少 16；越界会被裁剪，无效则回退全屏 |
| `--no-autostart` | 启动后不自动开始预览 |
| `--version` / `--help` | Qt 标准命令行信息（WIN32 程序，无控制台时不可见；可用日志确认启动） |

例：`LabBeamCapture.exe --region 100,100,1000,700 --fps 60`

## 日志

界面右下角显示实际路径。本机实测：

```text
C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log
```

日志包含启动环境、预览启动/停止、错误与每秒统计（目标/实测 fps、平均抓屏耗时、帧数、失败数、分辨率）。定位问题时优先提供日志尾部与复现时间。

## 当前实测（2026-12-27，本机）

| 场景 | 结果 |
|---|---|
| 全屏 2560×1440，目标 30 fps，运行 93.27 s | 平均 27.29 fps，平均抓屏 30.99 ms/帧，2545 帧，失败 0 |
| 区域 1000×700，目标 30 fps，运行 23.14 s | 平均 29.99 fps，平均抓屏 10.35 ms/帧，694 帧，失败 0 |
| 打包版独立运行 33.38 s | 平均 28.07 fps，平均抓屏 30.48 ms/帧，937 帧，失败 0 |
| 区域 1000×700，下拉 60 fps，运行 9.09 s | 平均 58.08 fps，平均抓屏 8.46 ms/帧，528 帧，失败 0 |
| 区域 1000×700，下拉 120 fps，运行 25.82 s | 平均 89.67 fps，平均抓屏 9.97 ms/帧，2315 帧，失败 0 |
| Qt Creator Release，全屏 30 fps，运行 11.56 s | 平均 29.14 fps，平均抓屏 26.35 ms/帧，337 帧，失败 0 |
| Qt Creator Debug，全屏 30 fps，运行 10.48 s | 平均 12.69 fps，平均抓屏 78.79 ms/帧（仅调试，不要用于看性能） |

这是单机单次实测（有其它桌面程序同时运行），不是承诺指标；完整记录和已知问题见 [docs/acceptance/phase-1a.md](../docs/acceptance/phase-1a.md)。

**已知环境问题**：本机 GamePP（游戏加加）覆盖层会注入 `GPP64.dll` 并在部分启动时导致 APPCRASH（Windows 事件日志确认）；表现为启动 1–2 秒后消失、日志停在 `Preview started`。如遇到，先退出 GamePP/关闭其覆盖层再启动。某个启动失败后还观察到退出码/日志缺失，未定位到除该注入外的其它原因。

## 代码结构

| 文件 | 职责 |
|---|---|
| `src/main.cpp` | QApplication、日志、命令行解析、窗口启动 |
| `src/capturetypes.h` | `CaptureConfig` / `CaptureStats` / `CaptureFrame` 与主屏物理尺寸接口 |
| `src/screencapturer.{h,cpp}` | GDI 资源管理（DIB section + BitBlt）、采集线程、节拍、时间戳、计数、错误处理 |
| `src/latestframeslot.h` | 线程安全单槽最新帧；GUI 预览与未来编码队列解耦 |
| `src/previewwidget.{h,cpp}` | 按比例绘制最新帧、占位提示、分辨率角标 |
| `src/regionselector.{h,cpp}` | 主屏全屏区域选择遮罩（拖拽、Esc、尺寸提示） |
| `src/mainwindow.{h,cpp}` | 界面、状态机（开始/停止/选区/错误）、定时更新预览与统计、日志路径 |
| `src/logging.{h,cpp}` | Qt 消息处理器：文件追加 + 镜像到原 handler/stderr |

### 设计要点

- 采集线程不做 UI；唯一跨线程通道是帧回调（只写入 `LatestFrameSlot`）和原子计数。没有无界的 Qt 信号队列。
- 采集线程每帧先进入 DIB -> 拷贝到 `QImage::Format_RGB32` 并置不透明 alpha；`CaptureFrame::capturedAt` 在像素拷贝完成后获取，阶段 1B 会用于 PTS。
- 全屏 2560×1440 的 GDI 抓屏 + 拷贝约 31 ms/帧，30 fps 目标下实测 27.3 fps；1000×700 区域约 10.4 ms/帧，达到 30 fps。这是 1B 选择编码输出/抓屏策略的输入数据。
- `--region` 与区域遮罩都把坐标作为物理像素传给 GDI；本机为 100% 缩放（DPR 1.0），高 DPI 的坐标换算代码已写但未做 125%/150% 实测。
- 目前只支持主屏；多屏、音频、编码、推流、信令均未实现。
- 区域遮罩的鼠标交互在编写时无法由我在不抢占你当前窗口焦点的情况下验证；`--region` 路径已验证区域采集与显示。请你手测一次遮罩选择（见验收文档“待你手测”）。

## 已知限制

- 锁屏、RDP 断开或没有交互式桌面时无法抓屏；当前错误路径会记录并提示。
- 无音频采集、无 H.264/AAC、无 FLV/RTMP、无 MediaMTX/WHEP/HLS、无信令。
- 全屏 2560×1440 未达到 30 fps 目标；阶段 1B 会结合编码开销决定是否默认 720p 输出或在采集侧做缩放。
- 应用未做单实例限制；重复启动会各自抓屏并写同一日志文件。

## 下一步（阶段 1B）

1. 加 FFmpeg 库查找与链接（libavformat/libavcodec/libavutil/libswscale/libswresample）；
2. 在采集线程与编码线程之间加有界原始帧队列（丢最旧策略、计数）；视频编码 → mux 队列；
3. 视频编码（libx264，初始 baseline/veryfast/zerolatency/2500 kbps/2 s GOP）→ 本地 FLV；先不做 RTMP，用 ffprobe/ffplay 验证后再进入 1C；
4. 补 PTS 与队列策略单测，写 `docs/acceptance/phase-1b.md`。
