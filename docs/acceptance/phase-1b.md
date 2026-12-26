# 阶段 1B 验收记录 — H.264 / 有界队列 / PTS / 本地 FLV

日期：2026-12-27  
版本：`0.2.0-stage1b`（Qt 6.11.1 MinGW / GCC 13.1.0 / FFmpeg 7.1.1 完整共享构建，含 libx264）  
验收方式：Release 构建 + headless 无窗口录制 + 不抢前台焦点的 GUI 端到端自测 + 单元测试 + ffprobe/ffmpeg 解码校验  
原始 FLV 与录制中界面截图包含你的桌面内容，验收后已删除；本文只保留数值、命令与日志摘录。

> 后续说明（1C）：本记录中的 `VideoPipeline` 已在 1C 更名为 `MediaPipeline`，并扩展为 H.264+AAC、本地 FLV 与 RTMP 双输出；界面也已在 1C 重做。本文件保留 1B 时点的名字、界面与数据，作为历史验收记录；1C 验收见 [phase-1c.md](phase-1c.md)。

## 1. 本阶段目标与完成范围

| 目标 | 结果 |
|---|---|
| FFmpeg 查找/链接（avformat/avcodec/avutil/swscale） | 完成；CMake 自动发现 FFmpeg 7.1.1；exe 旁自动复制运行时 DLL |
| 采集线程 → 编码 → 封装的线程解耦 | 完成；GDI 采集线程、sws/x264 编码线程、FLV 封装线程 |
| 有界队列与满队列策略 | 完成；原始帧 8（丢最旧）、编码包 32（丢最旧），计数；单元测试覆盖 |
| H.264 编码参数 | Constrained Baseline / 1280×720 / YUV420P / veryfast / zerolatency / B 帧 0 / GOP 2 s / 2500 kbps 目标 |
| 真实采集时间 PTS | 完成；首帧 0、1 ms 时间基、PTS/DTS 单调；时间轴钳制 0 |
| 本地 FLV 输出 | 完成；GUI 录制按钮/路径/状态 + headless 后台模式 |
| 有界队列/PTS 单元测试 | 完成；CTest 1/1 通过 |
| 文档/打包/验收 | 完成；新包 `LabBeamCapture-0.2.0-stage1b` |
| 音频、RTMP、MediaMTX、信令、WHEP/HLS | **未实现**，属于 1C 及后续阶段 |

**不包含**：麦克风采集/AAC、RTMP 推流、MediaMTX、转码边车、信令、观看页、延迟测量、自动重连。任何“端到端可看”的说法都不适用于 1B。

## 2. 构建与工程配置

- `capture-client/CMakeLists.txt`：版本 `0.2.0`；查找 FFmpeg（`FFMPEG_ROOT`/环境变量 → PATH 上 ffmpeg → Gyan WinGet 包目录）；链接 `avformat/avcodec/avutil/swscale`；POST_BUILD 复制 `avcodec-61/avformat-61/avutil-59/swscale-8/swresample-5` 到 exe 同目录；新增 `labbeam_core_tests` 与 CTest。
- Ninja Release 构建：`pwsh -File scripts/build-capture.ps1 -Test` → 构建成功、无编译警告；CTest 1/1 passed（0.08–0.10 s）。
- **模拟 Qt Creator 环境**：使用 `MinGW Makefiles`，PATH 仅保留系统目录与 MinGW（**不含 ffmpeg**），CMake 仍然通过 WinGet 回退找到 FFmpeg；configure + build 成功，FFmpeg DLL 复制成功。说明 Qt Creator 首次重建时可自动配置；未直接操作 Qt Creator 前台界面。
- Qt Creator 中原有构建目录是 1A 配置；下次点 Run 时会因 CMakeLists 变化重新配置并编译 1B。若 Qt Creator 没有自动触发，请执行“构建 → 运行 CMake”或重新 Configure。

### 遇到的真实问题：加载了 Qt 自带的 avcodec

首次 headless 运行报：

```text
Failed to start video pipeline: FFmpeg libx264 encoder was not found in this build
```

原因：Qt 6.11.1 的 `C:\Qt\6.11.1\mingw_64\bin` 也有 `avcodec-61.dll`（约 15.9 MB，无 libx264）；测试进程 PATH 中 Qt bin 在前，Windows 先加载了它。修复：把 Gyan FFmpeg（avcodec-61.dll 约 89 MB）的 5 个运行时 DLL 复制到 exe 同目录；Windows 优先加载 exe 目录的 DLL。修复后 headless 正常启动。打包脚本同样显式复制并覆盖。

## 3. 代码改动摘要

| 文件 | 内容 |
|---|---|
| `src/boundedqueue.h` | 线程安全有界队列：非阻塞 push、满队列淘汰最旧并计数、close 后耗尽、阻塞 pop、close/push 拒绝 |
| `src/timelineclock.h` | `FrameTimeline`：首帧 PTS 0、1 ms 真实时间差、重复/回退钳制 + 计数、reset |
| `src/videopipeline.{h,cpp}` | 原始帧队列 → sws_scale → libx264 → 包队列 → FLV；独立编码/封装线程；start/stop/flush；错误文本与统计；letterbox 缩放 |
| `src/framehub.h` | 采集回调与当前录制管线之间的线程安全挂接；停止时先摘除再冲刷 |
| `src/headlessrunner.{h,cpp}` | 无窗口录制模式；复用真实采集与管线；每秒/结束统计；非零退出码 |
| `src/main.cpp` | `--headless`、`--record`、`--duration`、`--no-activate`；版本 0.2.0；headless 区域裁剪与参数校验 |
| `src/mainwindow.{h,cpp}` | 本地录制行、录制状态、开始/停止按钮与路径浏览；自动启动预览；关闭/停止预览先收尾；录制统计日志；标题/阶段徽标 1B |
| `src/capturetypes.h` / `src/screencapturer.cpp` | `capturedAt` 改为采样起点时间（原有 1A 逻辑之外，仅改变时间戳取值）；抓屏耗时仍按完成时刻统计 |
| `CMakeLists.txt` | FFmpeg 查找/链接、运行时 DLL 复制、测试目标、版本号 |
| `scripts/build-capture.ps1` | FFmpeg 自动定位、`-FfmpegRoot`、`-Test` |
| `scripts/package-capture.ps1` | 新包名、FFmpeg 运行时复制、新版 README/启动脚本 |
| `tests/test_core.cpp` | 队列与时间轴测试 |

**未改变**：采集原语仍是 GDI；MediaMTX/FFmpeg CLI 等未参与 1B 运行。FFmpeg 在 1B 仅作为库集成（libx264 + FLV muxer）。

## 4. 验收 1：单元测试

```powershell
pwsh -File scripts/build-capture.ps1 -Test
# 或
ctest --test-dir capture-client/build --output-on-failure
```

结果：`1/1 Test #1: core_tests ... Passed`。

覆盖内容：

- 队列容量、FIFO、满队列丢最旧与 dropped 计数；
- close 后消费者耗尽剩余元素再返回 false；close 后 push 被拒绝且不计入 dropped；
- close 唤醒阻塞中的消费者；
- 时间轴首帧 0、33 ms 正常步进、缺口保留、重复/回退钳制（+1 ms 并计数）、reset 清零。

## 5. 验收 2：headless 实际录制（真实屏幕，不弹窗、不抢焦点）

命令模板：

```powershell
LabBeamCapture.exe --headless --record <输出路径> --duration <秒> --region x,y,w,h --fps 30|60|120
```

环境：Release 构建目录的 exe；headless 不创建窗口；启动期间你的键鼠未被占用。输出写在 `capture-client/build/`（项目目录）下，测试后删除。

### 5.1 区域 1000×700，目标 30 fps，12 s

日志摘录：

```text
[info] Headless recording started: output=...acceptance-30-region.flv region=0,0 1000x700 fps=30 duration=12s output_size=1280x720 bitrate=2500kbps
[info] Video pipeline: input 1000x700 -> fit 1028x720 into 1280x720 (offset 126,0)
[info] headless stats elapsed=12s capture_fps=29.98 frames_encoded=361 packets_written=361 raw_dropped=0 packet_dropped=0 bytes=2889716
[info] Headless recording finished: ok=1 ... file_bytes=2900815 capture_frames=361 encoded_frames=361 packets_written=361 raw_dropped=0 packet_dropped=0 timeline_clamps=0 elapsed=12.07s avg_capture_ms=10.70 error=none
```

| 指标 | 值 |
|---|---|
| 采集实测 | **29.98 fps**（目标 30），平均抓屏 10.70 ms |
| 编码/写出 | 361 帧 / 361 包，raw dropped 0，packet dropped 0 |
| 输出文件 | FLV，2,900,815 字节，时长 12.025 s |
| 视频 | H.264 Constrained Baseline，1280×720，YUV420P，`bit_rate=2500000` |
| 时间基 | 1/1000；361 包，7 个关键帧，首帧 PTS=0，末帧 12.025 s，PTS/DTS 单调不减，timeline clamps 0 |
| 解码 | `ffmpeg -v error -i file -map 0:v:0 -f rawvideo -pix_fmt yuv420p -y NUL` → exit 0 |

### 5.2 全屏 2560×1440，目标 30 fps，10 s

| 指标 | 值 |
|---|---|
| 采集实测 | **26.77 fps**（目标 30，未达），平均抓屏 31.62 ms |
| 编码/写出 | 270 帧 / 270 包，丢帧 0 |
| 输出 | FLV，2,711,369 字节，时长 10.043 s，H.264 Constrained Baseline 1280×720；解码 exit 0 |
| 备注 | 编码与采集同时抢 CPU；1A 仅预览时约 27.3 fps，1B 加编码后在这 10 s 窗口中约 26.8 fps |

### 5.3 区域 640×480，目标 60 fps，6 s

| 指标 | 值 |
|---|---|
| 采集实测 | **53.89 fps**（目标 60，未达），平均抓屏 7.30 ms |
| 编码/写出 | 329 帧 / 329 包，丢帧 0 |
| 输出 | FLV，538,146 字节，时长 6.086 s；Letterbox：640×480 → 960×720，左右各 160 像素黑边；解码 exit 0 |

### 5.4 关于 ffprobe 帧率与 null muxer 提示（实测发现，需知道）

- 30 fps 文件：`r_frame_rate=60/1`、`avg_frame_rate=1000/33`（约 30.3）；60 fps 文件：`r_frame_rate=120/1`、`avg_frame_rate=125/2`。这些是 FFmpeg 对 VFR 时间戳的启发式估值，不是我们编码的目标帧率；**包级时间戳才是准绳**（单调、首帧 0、时长与运行时长一致）。
- `ffmpeg -i file -f null -` 对 VFR 输入会打印 `Application provided invalid, non monotonically increasing dts to muxer ...` 的 null muxer 提示；文件本身可完整解码，`-f rawvideo`、`-f framecrc`、`-c copy -f null -` 均无该提示。验收解码统一使用 rawvideo。
- PTS 实测最小/平均/最大间隔（ms）：30 fps 区域 10.0 / 33.4 / 62.0；全屏 26.0 / 37.3 / 59.0；60 fps 区域 5.0 / 18.5 / 35.0。短间隔出现在一次抓屏超时后下一帧立即开始的场景；这是“真实采样时间 + 不补发”的结果，不用帧序号重排。

## 6. 验收 3：GUI 端到端（不抢前台焦点）

方式：`--no-autostart --no-activate --record F:\Code\LabBeam\capture-client\build\ui-gui-recording.flv` 启动 Release GUI，用 `PrintWindow` 抓窗口图，再用窗口消息向「开始录制 FLV」按钮发送鼠标按下/抬起（不调用 SetForegroundWindow，不移动真实鼠标）。这是为了不占用你的前台操作。

步骤与结果：

1. 初始停止状态，预览 IDLE；截图保存为 `docs/acceptance/phase-1b-ui.png`（静止界面，不含桌面内容）。
2. 点击「开始录制 FLV」；日志出现 `Preview started` 与 `Local recording started`，界面按钮变为「停止录制」（红色）、状态变红（录制中），预览 LIVE，路径/浏览按钮禁用。
3. 录制约 9.88 s 后点击「停止录制」；日志 `Local recording finished: ok=1 ... frames_encoded=276 packets_written=276 raw_dropped=0 packet_dropped=0 timeline_clamps=0 elapsed=9.88s file_bytes=3218079 error=none`；预览继续运行；随后关闭窗口，日志 `Preview stopped ...`、`LabBeamCapture exiting with code 0`。
4. 该 FLV：3,218,079 字节，ffprobe FLV 时长 9.818 s，H.264 Constrained Baseline 1280×720，rawvideo 解码 exit 0。
5. 录制期间采集/预览约 27.8–28.2 fps（全屏 30 fps 目标 + 预览 + 编码，未达 30）；记录期间未出现丢帧。

> 录制中的界面截图包含桌面内容，已删除；只保留停止状态截图。录制期间预览、按钮状态、日志与 FLV 均实际验证。
>
> GUI 验证覆盖了：预览未运行 → 点录制自动开始预览、开始录制、停止录制后预览继续、关闭窗口正常收尾。尚未由你亲自在桌面上用真实鼠标点一遍；请按 §8 手测。

**GUI 录制 FLV 验证**：276 帧，9.88 s 录制；ffprobe 时长 9.818 s；`ffmpeg -v error -i file -map 0:v:0 -f rawvideo -pix_fmt yuv420p -y NUL` exit 0。

## 7. 验收 4：打包与 Qt Creator

- 构建结果：`dist/LabBeamCapture-0.2.0-stage1b/`（目录约 175.1 MB；带 Qt/MinGW 运行库 + 5 个 FFmpeg DLL）与 `dist/LabBeamCapture-0.2.0-stage1b.zip`（68,478,778 字节）。
- 校验值：
  - `LabBeamCapture-0.2.0-stage1b.zip` SHA-256：`8C6035A540B0F08F00969E5660936669B368378A8A364EB21BBC6A14AB95AC38`
  - 包内 `LabBeamCapture.exe` SHA-256：`D0E6A6BD299657DD48D7FD4F41DFFED72A175D2CB246218BC3F56CCAA7FED168`
- 打包版 headless 复测（直接运行包内 exe，640×480 / 30 fps / 3 s）：exit 0，91 帧、30.03 fps、91 包写出、raw/packet 丢帧 0、FLV 356,907 B、时长 3.013 s；ffprobe H.264 Constrained Baseline 1280×720，rawvideo 解码 exit 0。说明包内 FFmpeg 运行时正确加载。
- 打包版 GUI 复测：`--no-autostart --no-activate` 启动成功，窗口标题 `LabBeam 采集与本地录制（阶段 1B）`；发送 WM_CLOSE 后正常关闭，日志退出码 0。
- 包内启动脚本：`启动LabBeam.cmd`（主）、`启动采集预览.cmd`（兼容）、`run-capture.cmd`；`README.txt` 已更新 1B 说明、数据与限制。
- Qt Creator：工程 CMake 已更新；已在干净 PATH 下用 MinGW Makefiles 验证 configure/build（FFmpeg 自动发现、DLL 复制成功）；下次 Run 需让 Qt Creator 完成 CMake 重配。**未直接在前台 Qt Creator 界面里重新构建 1B**（按你的要求尽量不抢前台）。
- 旧的 Qt Creator Debug 1A 实例已在测试后通过 WM_CLOSE 正常关闭（不是强杀）；测试用的 1B GUI 实例同样正常关闭。当前没有 LabBeamCapture 进程残留。

## 8. 待你手测（1B）

1. 双击新包 `启动LabBeam.cmd`，确认窗口标题/阶段徽标为 1B、采集设置下方出现「本地录制」行。
2. 直接点「开始录制 FLV」：确认预览自动开始、按钮变红为「停止录制」、状态显示 `录制中 · 编码 N 帧 · 丢 N`；等 5–10 s 再点停止，预期状态变为 `已保存 · 编码 N 帧 · 丢 0`，预览仍在继续。
3. 到界面显示的路径找到 `labbeam-<时间戳>.flv`，用 ffplay 或播放器播放；或者运行：
   `ffprobe -v error -show_entries stream=codec_name,profile,width,height,pix_fmt -show_entries format=format_name,duration,size -of default=noprint_wrappers=1 <file>`
4. 录制中点「停止预览」或直接关窗口：确认不崩溃、日志有 `Local recording finished`、文件可播放。
5. 点「浏览…」改到你自己可写的目录（如 `F:\videos\test.flv`），再录一次；如果路径写不进，记录报错与路径发我。
6. 在 Qt Creator 里点 Run（Release），确认 1B 重新配置/编译通过并能按上面步骤录制。
7. 可选：点「停止预览」后改 30/60/120，再开始预览；录制时这些控件应禁用。
8. 可选：`--fps 60` 录一小段，观察全屏/区域帧率与丢帧计数（不承诺 60 满帧）。

## 9. 已知问题与边界

| 问题 | 现状 / 处理 |
|---|---|
| 全屏 30 fps 未达标 | 1B 实测 26.8–28.2 fps（预览+编码）；区域 1000×700 约 30 fps。界面/日志如实显示；不伪造 |
| 60 fps 未达标 | 实测 53.89 fps；120 fps 未在编码路径复测。后续可评估编码预设/抓屏节奏/输出尺寸 |
| VFR 与 ffprobe r_frame_rate | 真实时间轴导致 VFR；以包 PTS 为准；null muxer 提示属验收命令选择问题，已改用 rawvideo 解码校验 |
| 默认输出路径 | 本机代理启动进程向 Videos/Downloads/Temp 写入失败（Permission denied），因此默认使用 `AppLocalDataLocation\recordings`；你的普通启动可能权限不同，可浏览选择任意可写目录 |
| GUI 录制路径 | 默认路径下的真实鼠标录制待你手测；我用 `--no-activate` + 消息注入验证了按钮/状态/FLV |
| 声音 | 未实现，FLV 仅视频轨 |
| 重连/异常恢复 | 未实现；录制仅在本地，失败会停管线并报错 |
| FFmpeg 运行时 DLL | 必须与 exe 同目录；Qt 自带 avcodec-61 缺 libx264，已通过目录优先规则避免 |
| 旧包 | `dist/LabBeamCapture-0.1.0-stage1a` 仍保留为历史；当前入口看 1B 新包 |

## 10. 结论

阶段 1B 的“H.264 编码 + 有界队列 + 真实 PTS + 本地 FLV + 可操作入口 + 可自动验收”已完成并取得本机真实数据：区域 1000×700 / 30 fps 达到目标，FLV 可完整解码，PTS 单调，队列丢弃计数为 0；全屏 30 fps 与 60 fps 目标存在真实缺口，已如实记录。音频、RTMP、MediaMTX、信令、WHEP/HLS 尚未开始（1C 起）。**等你完成 §8 的手测并确认后，再进入阶段 1C。**
