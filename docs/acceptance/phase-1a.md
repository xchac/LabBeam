# 阶段 1A 验收记录：采集 + 本地预览 + 独立入口

- 日期：2026-12-27
- 结论：**技术验收通过，入口/遮罩手测待用户确认；阶段 1A 暂记为“部分通过（环境干扰待确认）”**
- 范围：GDI 采集线程、全屏/区域采集、帧率目标、最新帧槽预览、区域遮罩（代码）、日志、构建/打包入口。
- 不在范围：音频、H.264/AAC、FLV/RTMP、MediaMTX、边车、信令、WHEP/HLS、Compose、延迟测量。

## 1. 环境

| 项 | 值 |
|---|---|
| 桌面 | 2560×1440，100% 缩放（96 DPI，Qt `devicePixelRatio=1.0`），交互式会话 |
| 硬件 | Ryzen 5 5600 / 15.9 GB RAM；检查时可用约 4.2 GB |
| Qt / 编译器 | Qt 6.11.1 MinGW 64-bit；GCC 13.1.0；Ninja 1.12.1；CMake 3.30.5 |
| 电源/负载 | 同时打开 DSH、Edge、抖音等桌面程序；非空载微基准 |
| 第三方注入 | GamePP（游戏加加）覆盖层运行中，曾加载 `GPP64.dll`（见 §5） |

## 2. 构建

```powershell
pwsh -NoProfile -File scripts/build-capture.ps1
```

结果：CMake configure + Ninja 构建成功，生成 `capture-client/build/LabBeamCapture.exe`（259,899 bytes），编译无警告；CMake 仅有未使用的 `CMAKE_C_COMPILER` 和不影响本阶段的 Vulkan headers 提示。

打包：

```powershell
pwsh -NoProfile -File scripts/package-capture.ps1
```

结果：`windeployqt` + MinGW 运行库（`libgcc_s_seh-1.dll`、`libstdc++-6.dll`、`libwinpthread-1.dll`）成功部署；生成：

- `dist/LabBeamCapture-0.1.0-stage1a/`：25 个文件，约 60.2 MB
- `dist/LabBeamCapture-0.1.0-stage1a.zip`：25,536,046 bytes（约 24.4 MiB / 25.5 MB）
- SHA256（最终打包）：
  - `LabBeamCapture.exe`：`2E004BADAF4B845E93D8464203719368BA3DB822447CAFE240B142D2E755D226`
  - `LabBeamCapture-0.1.0-stage1a.zip`：`C7540A6E1122E13577121F012DEE0C742D828334AE0AABE466632285C007D344`

包内包含 Qt6Core/Gui/Widgets/Network/Svg、平台插件、`启动采集预览.cmd`、`run-capture.cmd`、`README.txt`。`README.txt` 末尾加入了 GamePP 覆盖层冲突的提示。

## 3. 已验证项与真实数据

### 3.1 全屏预览（构建目录 exe，直接启动）

- 启动参数：无（自动开始预览）
- 运行时长：93.27 s
- 结果：**2545 帧，attempts 2545，失败 0；平均 27.29 fps（目标 30）；平均抓屏 30.99 ms/帧；分辨率 2560×1440**
- 停止：向主窗口发送 `WM_CLOSE`，日志出现 `Preview stopped` 与 `LabBeamCapture exiting with code 0`
- 视觉检查：截取应用窗口确认标题、预览区、统计栏与日志路径均正常（截图含个人桌面内容，不提交到仓库）

### 3.2 区域预览（打包 exe，命令行区域）

启动：

```powershell
dist\LabBeamCapture-0.1.0-stage1a\LabBeamCapture.exe --region 100,100,1000,700 --fps 30
```

运行时长：23.14 s  
结果：**694 帧，失败 0；平均 29.99 fps（目标 30）；平均抓屏 10.35 ms/帧；分辨率 1000×700**  
UI 显示“选定区域”“区域 1000 × 700 @ (100, 100)”；日志出现 `Initial region from command line: QRect(100,100 1000x700)`；停止后退出码 0。

### 3.3 打包版独立运行

- 直接启动 `dist\...\LabBeamCapture.exe`（带独立 stdio 重定向）并运行 33.38 s：
  **937 帧，失败 0；平均 28.07 fps（目标 30）；平均抓屏 30.48 ms/帧**；正常关闭，日志记录 `exiting with code 0`
- 结论：打包目录不依赖外部 Qt/MinGW PATH 即可启动和预览；应用日志写到：
  `C:\Users\xcx\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log`
  （界面右下角显示实际路径）

### 3.4 日志与退出

- 每秒统计日志包含：`target`、`measured_avg_fps`、`capture_ms_avg`、`frames`、`attempts`、`failures`、`size`、`elapsed`。
- 正常关闭记录 `Preview stopped` 与退出码 0；`WM_CLOSE` 关闭后进程退出。未见采集线程未回收导致的挂起。

## 4. 未完成/未验证项

| 项目 | 状态 | 说明 |
|---|---|---|
| Qt Creator 内打开并运行 | **待你手测** | 已用同一 `CMakeLists.txt` + Qt 6.11.1 MinGW 套件命令行构建成功；Qt Creator 已检测到 Kit。我未在 IDE 内实际点运行。首次打开若询问构建目录，请选独立目录。 |
| 双击 `启动采集预览.cmd` / Explorer 双击 exe | **待你手测** | 通过 `cmd start` / Explorer 的自动化启动在本会话中受进程/注入影响，未能作为可靠验收；请直接双击验证。 |
| 区域遮罩鼠标拖拽 | **待你手测** | 代码已实现，`--region` 路径已验证区域采集；遮罩的鼠标过程未由我实际拖动（避免抢占你当前窗口焦点）。 |
| “停止预览/开始预览”按钮与帧率下拉 | **待你手测** | UI 自动开始预览和 WM_CLOSE 关闭已验证；按钮点击未做真实鼠标操作。 |
| `--fps 20` 等其他目标值 | **未完成** | 2026-12-27 02:40 的 20 fps 测试在预览开始后遇到 GamePP 注入崩溃（见 §5），未拿到统计；帧率逻辑与 30 fps 验证一致，但不能说 20 fps 已验收。 |
| `--no-autostart` | 未测试 | 代码路径已实现。 |
| 高 DPI（125%/150%）坐标换算 | 未测试 | 本机为 100%；代码按 `devicePixelRatio` 换算，但未实测。 |
| 全屏达到 30 fps | **未达成** | 2560×1440 实测约 27.3 fps；1000×700 区域可稳定 30 fps。阶段 1B 会重新评估抓屏/缩放策略。 |
| 音频、H.264/AAC、FLV/RTMP、MediaMTX、边车、信令、WHEP/HLS、Compose、延迟 | 未实现 | 后续阶段。 |

## 5. 异常记录：GamePP 覆盖层注入导致崩溃

这是本机测试期间最重要的环境发现，**用户在运行前应知晓**。

- 现象：部分启动在 1–2 秒后窗口消失；应用日志停在 `Preview started`，没有 `Preview stopped`/`exiting` 记录。
- 证据：
  - 2026-12-27 02:39:31 与 02:39:33（同时段另一条 02:39:37）Windows Application Error 事件：
    `出错应用程序名称：LabBeamCapture.exe`，异常代码 `0xc0000005`，**出错模块 `GPP64.dll`**（GamePP 覆盖层）；另一条为 `ntdll.dll` 中的崩溃。
  - 运行目录中的 stderr 捕获到 `GAMEPP-IPC-OVERLAY` 的 `CreateSemaphore/CreateFileMapping` 失败日志，随后进程退出。
  - 出现注入错误日志的启动（如 2026-12-27 02:36:56 首次打包启动、02:40:27 的 20 fps 测试）均未持续运行；无注入错误的稳定启动持续 93.27 s / 33.38 s / 23.14 s。
  - 崩溃转储位于 `C:\Users\xcx\AppData\Local\CrashDumps\LabBeamCapture.exe.30528.dmp`（本机存在）。
- 判断：崩溃模块为第三方 GamePP 的 `GPP64.dll`，不是 Qt/采集代码模块；这属于本机注入冲突，但会表现为“我们的应用闪退”。
- 处理建议：
  1. 运行 LabBeam 前退出 GamePP 或关闭其覆盖层/游戏内注入，再双击启动；
  2. 若仍复现，记录时间点并把 `capture.log`、Windows 事件日志条目发我，继续定位；
  3. 不建议通过修改 GamePP 安装目录的方式绕过，除非你自己愿意；本项目不应依赖第三方覆盖层。
- 该问题不影响构建和采集逻辑，但**影响入口验收与演示稳定性**，必须在阶段 4 演示前关闭 GamePP 或换干净环境验证。

## 6. 待你手测清单

- [ ] 退出 GamePP / 关闭其覆盖层
- [ ] 双击 `dist\LabBeamCapture-0.1.0-stage1a\启动采集预览.cmd`（或 `LabBeamCapture.exe`）
- [ ] 确认窗口出现、自动预览主屏、统计栏有帧数和真实 fps、右下角日志路径可见
- [ ] 点击「停止预览」，再点击「开始预览」
- [ ] 选择「选定区域」→ 拖拽框选 → 确认预览分辨率/区域标签；Esc 取消一次
- [ ] 修改目标帧率（如 20 fps）并重新开始，观察实测 fps
- [ ] 在 Qt Creator 中打开 `capture-client/CMakeLists.txt`，用 `Desktop Qt 6.11.1 MinGW 64-bit` 运行
- [ ] 把结果（通过/失败、截图、日志尾部）发我；通过后进入阶段 1B

## 7. 下一步（阶段 1B 入口条件）

- 你确认入口可启动、遮罩/按钮可用（或至少接受当前环境问题）；
- 我随后做：FFmpeg 链接、视频编码、有界队列、PTS、本地 FLV、单测与 `phase-1b.md`。
- 如果 GamePP 冲突无法关闭，我会把“无 GamePP 环境”作为演示前置条件写入 README/面试稿，并尽量在阶段 4 用干净环境复核。
