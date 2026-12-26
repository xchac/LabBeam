# capture-client

C++17 + Qt 6 Widgets 采集录制端。**当前实现到阶段 1B：GDI 采集 + 预览 + H.264 编码 + 有界队列 + 真实时间轴 PTS + 本地 FLV 录制；含 Qt Creator 工程、独立打包和 headless 后台验收入口。**

阶段 1C 才会加入麦克风 AAC、FLV/RTMP 推流和 MediaMTX 接入；信令、边车、观看页尚未实现。

界面：卡片布局，帧率 **30 / 60 / 120 fps 下拉**（默认 30）；新增「本地录制」行（输出路径、浏览、开始/停止录制、录制状态）；下方 7 个实时指标卡；LIVE/IDLE 徽标。截图见 [docs/acceptance/phase-1b-ui.png](../docs/acceptance/phase-1b-ui.png)。

## 已实现功能

- Win32 GDI `CreateDIBSection + BitBlt` 抓屏，独立采集线程；主屏全屏或物理像素区域；区域遮罩拖拽、Esc 取消；`--region` 可直接指定。
- 目标帧率 30 / 60 / 120 fps（默认 30）；`steady_clock` 节拍，抓屏超时后不补发。
- 预览使用最新帧槽 `LatestFrameSlot`；GUI 慢不会阻塞采集。
- **阶段 1B 视频录制**：采集帧通过有界原始帧队列（容量 8，满则丢最旧）送入编码线程；`libswscale` 转 YUV420P 并等比缩放/黑边填充到 1280×720；`libx264`（Constrained Baseline、`veryfast`、`zerolatency`、B 帧 0、GOP 2 s、目标 2500 kbps）编码；编码包进入有界队列（容量 32，满则丢最旧）；独立封装线程写本地 FLV（`libavformat`），停止时冲刷编码器并写 trailer。
- **真实时间轴 PTS**：以采集线程采样时刻 `capturedAt` 计算，首帧 PTS=0，后续按真实时间差换算到 FLV 的 1 ms 时间基；丢帧/超时在时间轴上保留为缺口，不压缩成“帧序号 / fps”。重复/回退时间戳钳制为上一帧 +1 ms 并计数（本机编码测试为 0）。
- **本地录制 UI**：路径默认在应用数据目录的 `recordings\labbeam-<时间戳>.flv`，可浏览修改；「开始录制 FLV」在预览未运行时自动启动预览；停止录制后预览继续；停止预览/关闭窗口会先收尾录制；失败有错误日志与弹窗。
- **headless 后台验收模式**：`--headless --record <file> --duration <秒>` 不创建窗口、不抢前台焦点，使用与 GUI 相同的采集、队列、编码、封装代码，输出启动/每秒/结束统计。
- 日志：`qInfo/qWarning/qCritical` 写入文件，GUI 每秒记录采集统计和录制统计；右下角显示日志路径。
- 独立打包：`windeployqt` + MinGW 运行库 + FFmpeg 运行时 DLL；双击 `启动LabBeam.cmd`（兼容 `启动采集预览.cmd`）或 `LabBeamCapture.exe`。

## 运行

### 直接运行打包版

```text
dist\LabBeamCapture-0.2.0-stage1b\启动LabBeam.cmd
```

或双击同目录的 `LabBeamCapture.exe`。默认输出路径可在界面查看/修改：

```text
C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv
```

> 打包目录里必须保留 `avcodec-61.dll` 等 FFmpeg DLL；它们是动态链接依赖。Qt 6.11 MinGW 套件自己也带一个不含 libx264 的 `avcodec-61.dll`，本程序把完整的 Gyan FFmpeg 运行时放在 exe 同目录，利用 Windows 的“可执行文件目录优先”规则避免加载错版本。

### Qt Creator（开发）

本机已配置完成（Kit `Desktop Qt 6.11.1 MinGW 64-bit`，**Release** 为当前配置）。阶段 1B 改了 `CMakeLists.txt`、增加了 FFmpeg 依赖；下次在 Qt Creator 构建时通常会自动重新配置，然后点运行（Ctrl+R）即可。**我本轮没有在前台 Qt Creator 界面里重建 1B**（尽量不抢你的前台），但已在干净 PATH、无 ffmpeg 的 MinGW Makefiles 环境验证 configure/build 通过；若 Qt Creator 没自动重配，请执行“构建 → 运行 CMake”或重新 Configure。

- **请用 Release**：Debug 在 1A 全屏约 12.7 fps，Release 约 29 fps（仅预览）；编码调试请用 Release。
- 换机器/重新克隆后首次配置：
  1. 打开 `capture-client/CMakeLists.txt`；
  2. 选择 Kit：**Desktop Qt 6.11.1 MinGW 64-bit**；
  3. 底部切到“项目”模式，确认 Debug/Release 构建目录后点击 **Configure Project**；
  4. 左下角切到 Release，点击运行。
- FFmpeg 查找顺序（见 `CMakeLists.txt`）：`-DFFMPEG_ROOT` / `FFMPEG_ROOT` 环境变量 → PATH 上的 `ffmpeg.exe` 推导根目录 → Gyan FFmpeg WinGet 包目录。本机 Qt Creator 可直接命中第三个；也可在 CMake 配置中手动设 `FFMPEG_ROOT`。
- 清理并重建后首次构建会把 FFmpeg DLL 复制到 exe 旁（POST_BUILD），所以 Qt Creator 运行目录也能加载完整 FFmpeg。我已在“干净 PATH、无 ffmpeg、MinGW Makefiles”的模拟 Qt Creator 环境中验证 configure + build 通过。
- 配置保存在 `capture-client/.qtcreator/CMakeLists.txt.user`（git 忽略）；构建目录为 `capture-client/build/Desktop_Qt_6_11_1_MinGW_64_bit_*`。

### 命令行构建 / 测试 / 打包

```powershell
pwsh -File scripts/build-capture.ps1 -Test   # Ninja Release 构建 + ctest
pwsh -File scripts/package-capture.ps1       # 生成 dist/LabBeamCapture-0.2.0-stage1b 和 zip
```

脚本默认路径：Qt `C:\Qt\6.11.1\mingw_64`、MinGW `C:\Qt\Tools\mingw1310_64\bin`、Ninja `C:\Qt\Tools\Ninja`、CMake `C:\Qt\Tools\CMake_64\bin\cmake.exe`、FFmpeg 7.1.1 从 PATH/WinGet 自动发现。换机器用 `-QtRoot`、`-MingwBin`、`-NinjaDir`、`-CMakeExe`、`-FfmpegRoot` 覆盖。

## 命令行参数

```text
LabBeamCapture.exe [--fps 30|60|120] [--region x,y,w,h] [--no-autostart]
                   [--record file.flv] [--no-activate]
                   [--headless --record file.flv --duration 10]
```

| 参数 | 说明 |
|---|---|
| `--fps N` | 目标帧率只能为 30、60、120，默认 30；非法值记录警告并回退 30 |
| `--region x,y,w,h` | 主屏物理像素区域；宽高至少 16；越界裁剪，无效回退全屏 |
| `--no-autostart` | GUI 启动后不自动开始预览 |
| `--record file.flv` | GUI：预填录制路径；headless：必填输出路径 |
| `--headless` | 无窗口运行采集→编码→FLV；配合 `--record`、`--duration`；不抢前台焦点 |
| `--duration N` | headless 录制时长（1–3600 秒），默认 10 |
| `--no-activate` | GUI 窗口显示但不激活（不抢前台焦点；用于后台自测） |
| `--version` / `--help` | Qt 标准信息（WIN32 程序无控制台时不可见） |

示例：

```powershell
# GUI：不自动开始；录制路径预填到项目构建目录
LabBeamCapture.exe --no-autostart --record F:\tmp\demo.flv

# 后台自动验收：1000x700 区域，30 fps，录 12 秒（不弹窗）
LabBeamCapture.exe --headless --record F:\tmp\acceptance.flv --duration 12 --region 0,0,1000,700 --fps 30
```

## 录制参数（阶段 1B 默认值，均为初始值而非承诺指标）

| 项 | 值 |
|---|---|
| 编码器 | FFmpeg 7.1.1 `libx264`，Constrained Baseline |
| 输出 | 1280×720、YUV420P、GOP 2 s、B 帧 0、`veryfast`、`zerolatency`、目标 2500 kbps |
| 队列 | 原始帧 8（丢最旧）；编码包 32（丢最旧） |
| 时间基 | 视频 `1/1000`；首帧 PTS=0，真实采集时间差 |
| 容器 | FLV 本地文件（视频流；无音频） |
| 源区域 | 保持宽高比缩放，空白处黑边（如 1000×700 → 1028×720，左右各 126 像素） |
| 日志统计 | 采集 fps、抓屏耗时、队列丢帧、编码帧数、写出包数、payload 字节数、时间轴钳制次数 |

## 日志

```text
C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log
```

包含启动环境、播放/录制启停、FFmpeg 警告/错误、每秒采集统计与录制统计。示例（真实测试）：

```text
[info] Preview started: target=30 fps region=0,0 1000x700
[info] Local recording started: output=... target=30 fps ...
[info] stats target=30 fps measured_avg_fps=29.98 capture_ms_avg=10.70 frames=361 ... elapsed=12.0s
[info] recording stats encoded=361 packets_written=361 raw_dropped=0 packet_dropped=0 ...
[info] Local recording finished: ok=1 file_bytes=2900815 frames_encoded=361 packets_written=361 raw_dropped=0 packet_dropped=0 timeline_clamps=0 elapsed=12.07s error=none
```

## 本机实测（2026-12-27，Release，非承诺值）

**无窗口 headless（同一 `VideoPipeline` 代码）**：

| 场景 | 采集实测 | 编码/写出 | 丢帧 | 输出 |
|---|---|---|---|---|
| 区域 1000×700，30 fps，12 s | **29.98 fps**，平均抓屏 10.70 ms | 361 帧 / 361 包 | raw 0 / packet 0 | 2,900,815 B，FLV 时长 12.025 s |
| 全屏 2560×1440，30 fps，10 s | **26.77 fps**，平均抓屏 31.62 ms | 270 帧 / 270 包 | raw 0 / packet 0 | 2,711,369 B，时长 10.043 s |
| 区域 640×480，60 fps，6 s | **53.89 fps**，平均抓屏 7.30 ms | 329 帧 / 329 包 | raw 0 / packet 0 | 538,146 B，时长 6.086 s |

三个文件均为 FLV / H.264 Constrained Baseline / 1280×720 / YUV420P，包级 PTS、DTS 单调不减，首帧 PTS=0；`ffmpeg -v error -i file -map 0:v:0 -f rawvideo -pix_fmt yuv420p -y NUL` 解码 exit 0。

**GUI 端到端（不抢焦点的窗口自测）**：初始停止 → 点击「开始录制 FLV」自动启动预览并开始录制（全屏 30 fps，UI 预览同时运行）→ 约 9.88 s 后点击「停止录制」，预览继续 → 关闭窗口。日志：编码 276 帧、写出 276 包、raw/packet 丢帧 0、时间轴钳制 0、文件 3,218,079 B；ffprobe 时长 9.818 s，纯解码 exit 0；退出码 0。窗口测试用 `--no-activate` 和窗口消息注入，不占用你的键盘鼠标。

**单元测试**（`ctest --test-dir capture-client/build --output-on-failure`，1/1 通过）：

- `BoundedQueue`：容量/顺序、满队列淘汰最旧并计数、close 后耗尽剩余、关闭后拒绝 push、close 唤醒阻塞消费者。
- `FrameTimeline`：首帧 0、真实间隔保留、重复/回退时间戳钳制计数、reset。

**构建**：

- Ninja Release：通过，无编译警告；`-Test` CTest 1/1。
- 模拟 Qt Creator 环境（MinGW Makefiles、PATH 只有系统与 MinGW、无 ffmpeg）：FFmpeg 自动发现、configure/build 通过，FFmpeg DLL 复制到 exe 旁成功。

详细验收记录与已知问题：[docs/acceptance/phase-1b.md](../docs/acceptance/phase-1b.md)。

## 代码结构

| 文件 | 职责 |
|---|---|
| `src/main.cpp` | QApplication、日志、命令行解析、headless/GUI 分流 |
| `src/capturetypes.h` | `CaptureConfig` / `CaptureStats` / `CaptureFrame`、主屏物理尺寸接口 |
| `src/screencapturer.{h,cpp}` | GDI 资源管理、采集线程、节拍、采样时间戳、计数、错误处理 |
| `src/latestframeslot.h` | 线程安全单槽最新帧（预览） |
| `src/boundedqueue.h` | 线程安全有界队列（丢最旧、close 后耗尽、阻塞 pop、计数） |
| `src/timelineclock.h` | 真实时间轴 PTS 计算与单调钳制（纯 C++，可单测） |
| `src/videopipeline.{h,cpp}` | 有界队列 + sws_scale + libx264 + FLV 封装线程；状态/错误/统计 |
| `src/framehub.h` | 采集回调与当前录制管线之间的线程安全挂接点 |
| `src/headlessrunner.{h,cpp}` | 无窗口录制验收入口，复用采集与管线的真实代码 |
| `src/previewwidget.{h,cpp}` | 按比例绘制最新帧、占位提示、分辨率角标 |
| `src/regionselector.{h,cpp}` | 主屏覆盖选区（拖拽、Esc） |
| `src/mainwindow.{h,cpp}` | 界面、预览/录制状态机、定时预览与统计、日志路径 |
| `src/logging.{h,cpp}` | Qt 消息处理器：文件追加 + 镜像到原 handler/stderr |
| `tests/test_core.cpp` | 队列与时间轴单元测试（不依赖 FFmpeg/Qt） |

### 设计要点

- **线程边界**：采集线程只做 GDI + 时间戳 + 非阻塞投递；编码线程只做 sws_scale + x264；封装线程独占 `AVFormatContext` 写 FLV。GUI 线程不碰编码/文件写入。队列满时生产者不阻塞；本机 1B 实测 raw/packet 丢帧均为 0，满队列策略由单测覆盖。
- **停止与冲刷**：停止录制 = 摘除 hub → close 原始帧队列 → 编码线程编码完剩余帧、送 null 帧 flush → close 包队列 → 封装线程写剩余包与 FLV trailer → join。停止预览/关闭窗口先走同一路径，再停采集。
- **时间轴**：`CaptureFrame::capturedAt` 取在采样起点（不是拷贝完成点），避免把抓屏耗时叠加到 PTS；`FrameTimeline` 把真实时间差映射到 1 ms 并保证单调。
- **缩放/颜色**：源 `Format_RGB32` 作为 BGRA 输入 sws_scale；等比适配后居中，黑边按 limited-range（Y=16, U/V=128）填充。
- **FFmpeg 运行时陷阱**：Qt 6.11 的 bin 目录也含 `avcodec-61.dll`（无 libx264），若从 PATH 先加载会报 “libx264 encoder was not found”。构建后把 Gyan FFmpeg 的 5 个 DLL 复制到 exe 同目录解决；打包脚本同样显式复制。
- **默认输出路径**：用 `AppLocalDataLocation\recordings`。本机代理启动进程对 Videos/Downloads/Temp 的写入会得到 Permission denied，而应用数据目录与项目目录可写；界面仍允许浏览到其它路径，失败会弹窗并写日志。
- **错误路径**：编码器初始化、打开文件、写头、编码、写包、写 trailer 失败都会带上 FFmpeg 错误文本；录制中失败会停止管线、保留预览并在状态/日志中体现。
- **VFR 说明**：PTS 按真实时间，所以 FLV 是可变帧率；`ffprobe` 的 `r_frame_rate`/`avg_frame_rate` 是启发式估值（如 60/1、1000/33），以 packet 时间戳为准。对 VFR 输入执行 `ffmpeg -i file -f null -` 时，null muxer 可能打印重复 DTS 提示；纯解码请用 rawvideo/framecrc 检查（已通过）。

## 已知限制

- 本阶段（1B）**无音频**、**无 RTMP 推送**、无 MediaMTX/WHEP/HLS、无信令；这些是 1C 及后续阶段。录出的 FLV 只有 H.264 视频轨。
- 全屏 2560×1440 目标 30 fps：仅预览约 27–29 fps；加编码/预览后实测 26.8–28.2 fps，未达 30；1000×700 区域可达约 30 fps。界面与日志显示真实值，不调数字。
- 60 fps 目标实测约 54 fps、120 fps 目标尚未在 1B 编码路径复测（1A 仅预览时约 89.7 fps）；队列与 PTS 逻辑支持 30/60/120。
- 本地 FLV 为 VFR；如播放器强制按 30 fps 重采样，时间轴以包 PTS 为准。
- 结束/关闭时的冲刷是尽力而为：若编码或写盘已失败，trailer 可能不完整，日志会标记 error。
- 锁屏、RDP 断开或无交互式桌面时无法抓屏。
- 无单实例限制；重复启动会各自抓屏并写同一日志文件。
- 尚未由你手测 1B 新界面（开始/停止录制、自定义路径、关闭时收尾）；我的 GUI 验证使用了 `--no-activate` 与窗口消息，不等于你的鼠标实测。
- 本机 1A 曾遇到 GamePP 覆盖层注入导致偶发崩溃；如启动 1–2 秒内窗口消失或日志停在 `Preview started`，先退出 GamePP / 关闭其覆盖层再试。

## 下一步（阶段 1C）

1. 麦克风采集（`QAudioSource`）与 AAC 编码（FFmpeg 原生 AAC，目标 48 kHz/立体声/128 kbps）；音频包队列（失败策略先短等再丢最旧）。
2. 视频/音频共用起始时间 epoch，封装线程按 DTS 有序交错；FLV 同时写视频与音频轨。
3. 把输出目标从本地文件切到 RTMP（`rtmp://127.0.0.1:1935/room_<id>`），先无 MediaMTX 时用本地 ffmpeg 监听或直接安装 MediaMTX 验收。
4. 安装 Go/MediaMTX 到 `.tools/`，完成 1C 验收：ffprobe H.264+AAC、连续解码、时长与日志、MediaMTX ingest 状态。
5. 补 `docs/acceptance/phase-1c.md`，更新 README/架构/面试稿；保留失败/重试边界，不把未做的重连说成已实现。
