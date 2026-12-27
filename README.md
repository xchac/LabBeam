# LabBeam

屏幕流媒体链路个人项目：**C++/Qt 采集推流端 + MediaMTX（集成）+ Go 信令 + Go 转码边车 + 静态观看页**。

目标不是堆功能，而是每层数据流都能讲清、每个模块都能演示、自研与集成边界经得起追问。

> **当前进度：阶段 2（媒体观看链路）已实现并在本机实测。** 阶段 1D 采集端多页工作台与 0.4.2 修复（自绘标题栏、预览中更换采集范围）保持不变；阶段 2 新增 MediaMTX 原路径 HLS/WHEP 行为验证、Go 转码边车（`room_<id>` → `webrtc_<id>`，H.264 copy + AAC→Opus）、静态观看页（WHEP 优先 / HLS 回退，hls.js 1.7.5）、MediaMTX CORS/ICE/LL-HLS/内置录制开关，以及 WHEP 与 HLS 的端到端延迟初测。
> 阶段 3–4（Go 信令 + 采集端/观看页控制面接入 + 断线测试、Docker Compose、README/架构/面试定稿）尚未实现，不会写成已完成。原路径 WHEP 仅视频（带音频 WebRTC 必须走边车派生路径），这是实测结论，不是推测。

## 现在就能自己启动

### 方式一：双击独立包（推荐先验证）

本地打包产物位于 `dist/LabBeamCapture-0.4.2-stage1d/`，压缩包为 `dist/LabBeamCapture-0.4.2-stage1d.zip`（99,873,535 字节，SHA-256 `9D346DC1187040C326F14FB778F4423E35DC09CB851430BDD95451FD05609391`）。`dist/` 仅保留在本地，未同步到仓库；从仓库克隆后请先按方式四在本地打包。**该包是采集端 0.4.2-stage1d 包，不包含阶段 2 新增的 Go 边车/观看页；阶段 2 的本地观看链路从仓库脚本启动（见方式二）。**

- **只做本地 FLV 录制（含麦克风）**：双击 `启动LabBeam.cmd`（或 `LabBeamCapture.exe`；兼容旧名 `启动采集预览.cmd`）。
- **做 RTMP 推流**：双击 `启动全套.cmd` — 先启动包内 MediaMTX（弹出一个日志窗口），约 2 秒后再启动 LabBeam；也可分别双击 `启动MediaMTX.cmd` 和 `启动LabBeam.cmd`。
- 界面：顶部为**自绘无边框标题栏**，背景与页面统一；最左是软件图标 + `LabBeam` + “采集工作台” + 阶段徽标，右侧是 LIVE/IDLE、录制/推流状态、「停止输出」以及最小化/最大化(还原)/关闭按钮；可拖动、双击最大化/还原、窗口边缘缩放，保留系统圆角/描边与任务栏图标。下面是页面标签「采集 / 性能 / 输出 / 日志 / 关于」；底部状态栏；错误走内联 InfoBar；默认 1320×900、最小 1120×760。
- **采集页**：固定 4 张核心指标卡（实测帧率、输出码率、抓屏耗时、丢帧；主页面无自定义入口）；左侧实时预览；右侧画面 / 输出 / 控制。
  - **预览中更换采集范围**：点击「选定区域」会先暂停预览并打开框选，选完自动按新区域恢复预览；Esc/取消恢复原模式和预览。点击「主屏全屏」立即切回全屏并继续预览。原「框选区域…」按钮已移除，「选定区域」既是模式也是唯一入口，已激活时再次点击可重新框选。录制/推流进行中仍禁用范围切换，停止输出后可改。
- **性能页**：左侧列出**全部 12 项指标**（11 项真实 + 队列深度“后续”占位）；每行有拖拽手柄（⋮⋮），选中行可用「上移 / 下移 / 置顶 / 恢复默认」，也支持 `Alt+↑ / Alt+↓ / Alt+Home`；顺序写入 `ui.ini`（`ui/performanceOrder`）重启保留；顶部标签下划线与左侧选中高亮均有滑动动画；右侧为 60s 大图、概览/详情、窗口统计与口径说明。
- **输出页**：真实本地 FLV / RTMP 输出会话历史（`output-history.json`，最多 80 条），摘要、筛选、进行中实时刷新、打开文件/文件夹、复制路径/地址；重启后仍显示；不删除任何输出文件。
- **日志页**：读取真实 `capture.log`，加载最近 400 行后约 400ms 尾随；级别筛选、搜索、自动跟随、重新加载、打开日志文件/文件夹、清空视图（只清显示）。
- **关于页**：版本、自研/集成边界、环境、路径与常用命令。
- 输出目标二选一：**本地 FLV** 或 **RTMP 推流**（房间号按 `rtmp://127.0.0.1:1935/room_<房间>` 解析，或完整 `rtmp(s)://` 地址）；麦克风默认开启；不支持 48k/2ch/Int16 或启动失败时自动降级仅视频并提示。
- 默认本地输出路径（界面可改）：

```text
C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv
```

> 包内已带 Qt（Widgets/Multimedia）、MinGW、FFmpeg 7.1.1、MediaMTX v1.23.0（exe/config/LICENSE），不需要安装 Qt/FFmpeg/MediaMTX，也不需要打开 Qt Creator。  
> 包内 MediaMTX 用于本地 RTMP ingest（以及兼容阶段 2 的 HLS/WHEP 观看）；边车、观看页、信令按阶段提供。阶段 2 的 `-Record` 录制开关、CORS/ICE/LL-HLS 明确配置在仓库 `deploy/mediamtx/mediamtx.yml` 与 `scripts/run-mediamtx.ps1` 中。

> 界面预览截图、验收记录与模块文档仅保留在本地 `docs/` 与各模块目录中，未同步到仓库。

> 本地 `docs/acceptance/` 中的采集页预览图是**安全空态**：最终构建没能拿到干净的实时预览截图（受控品牌源 viewer 在最后一轮被系统拒绝置顶；出现的含桌面中间图已立即删除，未进入交付）。实时指标证据在本地性能/日志/输出页截图中。交付前已清理测试录制文件、`output-history.json` 与 `ui.ini`，首次启动为空历史、默认排序；`capture.log` 保留为真实日志。

### 方式二：阶段 2 本地观看链路（WHEP / HLS）

阶段 2 的边车与观看页在本机作为独立进程运行（信令与 Compose 属于阶段 3/4）。需要本机有 Go（构建边车）、Node.js（只用于本地静态观看页托管；阶段 3 改由信令托管）、FFmpeg 与 MediaMTX（`scripts/run-mediamtx.ps1` 从 `.tools` 启动）。以下命令在仓库根用 PowerShell 执行；边车、观看页各占一个终端。若 `run-mediamtx.ps1` 占用当前终端，另开终端执行后续步骤。

```powershell
# 终端 1：MediaMTX（仓库配置：CORS、LL-HLS、WebRTC ICE、内置录制默认关闭）
pwsh -File scripts/run-mediamtx.ps1
# 需要 MediaMTX 内置录制时改用下面命令；录制写入 .tools/recordings/<path>/，-Stop 停止
# pwsh -File scripts/run-mediamtx.ps1 -Record

# 终端 2：构建并启动 Go 边车（首次先构建；-Test 会先跑 go vet + go test）
pwsh -File scripts/build-sidecar.ps1 -Test
$env:MEDIAMTX_API_URL='http://127.0.0.1:9997'
$env:MEDIAMTX_RTSP_URL='rtsp://127.0.0.1:8554'
# FFmpeg 在 PATH 上时可不设；否则把它设成 ffmpeg.exe 完整路径，例如：
# $env:FFMPEG_BIN=(Get-Command ffmpeg.exe).Source
.\.tools\sidecar-dev\bin\labbeam-sidecar.exe
# 与其它实例共用 MediaMTX 时，可只处理指定房间：
# $env:SIDECAR_ROOM_ALLOWLIST='room_<id>'

# 终端 3：观看页本地静态服务（仅开发/验收；默认 http://127.0.0.1:8081/）
pwsh -File scripts/serve-web-viewer.ps1

# 终端 4：采集端往房间推流（GUI 或 headless 任选）
# GUI：输出目标选「RTMP 推流」，房间号填 <id>，开始推流
capture-client\build\LabBeamCapture.exe --headless --rtmp <id> --duration 60 --fps 30
```

浏览器打开 `http://127.0.0.1:8081/?room=<id>&host=127.0.0.1`，点击「开始观看」：

- 边车运行且源带音频时，优先走 **WebRTC（WHEP，派生路径 `webrtc_<id>`）**：H.264 视频直通 + Opus 音频；
- 没有派生路径、WHEP 失败/超时/无帧时，自动回退 **HLS（原路径 `room_<id>`）**：H.264 + AAC，LL-HLS；
- 页面明确显示 WebRTC / HLS 回退 / 离线 / 已中断及原因；点击前不发起媒体请求；支持停止/重试；
- 调试原路径 WHEP 可用 `?room=<id>&whepPath=room_<id>`：能看到视频但**没有音频**（MediaMTX 跳过 AAC 轨），主链路不要这样配。

> 阶段 2 不包含信令：房间号由 URL/输入框固定，页面不显示 host 在线状态/WS 重连/Token；媒体地址固定 `http://127.0.0.1`，仅本机验收。MediaMTX 录制只使用其内置开关（默认关闭，`-Record` 临时启用），不做自研录制/回放 UI。
>
> 观看页不依赖 CDN：hls.js **1.7.5**（Apache-2.0，`web-viewer/vendor/hls.min.js`，SHA-256 `99A4302FC2142D36C221AB34A88A0804EFE1F4670B4420DA8E2A712F4F77D85A`）随仓库 vendored，许可证在 `web-viewer/vendor/hls.js.LICENSE.txt`；来源/升级记录见本地 `web-viewer/vendor/README.md`。

### 方式三：Qt Creator 里运行

> **启动后几秒异常退出？先看这里（2026-12-27 实测）**：如果 Qt Creator 的 Application Output 出现 `GAMEPP-IPC-OVERLAY` / `GPP64.dll` 字样，程序在“Preview started”几秒后异常终止（事件查看器里 APPCRASH 的出错模块为 `C:\Users\<用户名>\AppData\Local\GamePPSDK\...\GPP64.dll`），原因是**游戏加加（GamePP）的覆盖层注入**，不是工程/构建坏了。处理：
> 1. 退出游戏加加（托盘图标退出），或运行 `pwsh -File scripts/stop-gamepp-overlay.ps1` 关闭它的覆盖层进程；
> 2. 在 Qt Creator 里重新点运行即可（无需重装/重配）；
> 3. 本机计划任务 `GamePlusPlus` 会在登录时启动 GamePP，若不禁用它，下次登录后问题会重现。禁用需要管理员权限：`Disable-ScheduledTask -TaskName GamePlusPlus`（或在“任务计划程序”中禁用，或在游戏加加设置中关闭开机自启/游戏内覆盖）。
> 若崩溃后任务管理器/Qt Creator 里残留无窗口的 `LabBeamCapture.exe` 记录，重启 Qt Creator 即可清除；不影响再次运行。

本机 Kit `Desktop Qt 6.11.1 MinGW 64-bit`、Release 配置。1D 新增了 `src/ui/` 页面组件与 `src/logtail.*`、`src/outputhistory.*`；**0.4.1 又把系统标题栏替换为自绘无边框标题栏**（新增 `src/ui/apptitlebar.*`，CMake 增加 `dwmapi` 链接）；**0.4.2 支持预览中直接更换采集范围并移除重复的「框选区域…」按钮**（`mainwindow.h/.cpp`，采集/推流管线未改；行为见上方采集页说明）。下次构建通常会重新配置，然后点运行（Ctrl+R）。如未自动重新配置，点“构建 → 运行 CMake / Reconfigure”。

- **用 Release**（1A 实测 Debug 全屏约 12.7 fps，Release 约 29 fps）。
- Lead 用命令行 Ninja 与**干净 PATH 的 MinGW Makefiles**（与 Qt Creator 同生成器）验证了 1D 构建与 CTest 3/3；**0.4.1 标题栏改动后，Ninja 与干净环境构建、CTest 3/3 均已再次通过**；**0.4.2 区域切换改动后，Ninja Release 构建与 CTest 3/3 通过**；**未在前台 Qt Creator 界面重建 1D/0.4.1/0.4.2**。
- 0.4.1 标题栏已用真实鼠标验证：标题栏拖动、右边缘缩放、双击最大化/还原、自绘最小化/最大化/还原/关闭按钮；窗口按钮点击与拖动/缩放互不冲突。无边框窗口使用 `WS_THICKFRAME` + `WM_NCCALCSIZE` 保持整窗客户区，`WM_NCHITTEST` 处理边框缩放/标题栏命中，原生行为由系统与 DWM 提供；Aero Snap / Win+↑ 未单独测试。截图见本地 `docs/acceptance/phase-1d-titlebar.png`（仅本地，未同步仓库）。
- 0.4.2 区域切换已在真实应用窗口上验证（定向窗口消息，未占用当前键鼠）：预览中打开选区时预览暂停为 IDLE，取消后恢复原区域与 LIVE；选择新区域后约 701×401 @ (260,220) 并恢复 LIVE；切到全屏 2560×1440 并继续 LIVE；全屏下框选取消恢复全屏 + LIVE。标题栏/区域切换与最新空态全窗截图见本地 `docs/acceptance/`（`phase-1d-titlebar.png`、`phase-1d-region-*.png`、`phase-1d-042-ui.png`，仅本地，未同步仓库）。
- FFmpeg 查找顺序：`FFMPEG_ROOT` → PATH 上 ffmpeg → Gyan WinGet 包目录；构建后复制完整 FFmpeg DLL 到 exe 旁，避免 Qt 自带缺 libx264 的 avcodec。
- 本机配置在 `capture-client/.qtcreator/CMakeLists.txt.user`（git 忽略，仅本地）。

### 方式四：命令行构建 / 测试 / 打包

```powershell
pwsh -File scripts/build-capture.ps1 -Test    # Release、Ninja + CTest 3/3
pwsh -File scripts/build-sidecar.ps1 -Test    # Go vet/test + exe -> .tools/sidecar-dev/bin
pwsh -File scripts/run-mediamtx.ps1           # 本机 MediaMTX（注意：脚本会让调用终端等到 MediaMTX 停止；自动化可用包内 exe 或直接启动）
pwsh -File scripts/run-mediamtx.ps1 -Record   # 临时启用 MediaMTX 内置录制（.tools/recordings）
pwsh -File scripts/run-mediamtx.ps1 -Stop
pwsh -File scripts/serve-web-viewer.ps1       # 观看页本地静态服务 :8081（Node，仅开发/验收）
pwsh -File scripts/package-capture.ps1        # dist/LabBeamCapture-0.4.2-stage1d + zip（采集端包；不含阶段 2 服务）

# 无窗口 headless（不抢焦点）：
capture-client\build\LabBeamCapture.exe --headless --record F:\tmp\av.flv --duration 10 --region 0,0,1000,700 --fps 30
capture-client\build\LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --fps 30   # 需 MediaMTX 已运行
capture-client\build\LabBeamCapture.exe --headless --record F:\tmp\video.flv --duration 4 --no-audio
```

更多参数、日志与排查见本机 `capture-client/README.md` 与 `deploy/README.md`（文档仅本地保留，未同步到仓库）。

## 当前已验证（真实记录，2026-12-27）

| 检查项 | 结果 |
|---|---|
| **单元测试** | CTest **3/3 通过**：`core_tests`（队列/PTS/共享 epoch/等待后丢弃）、`ui_logic_tests`（指标口径 + 核心 4 卡 + 性能排序归一化/持久化 + 音频状态）、`state_tests`（日志解析/尾随/半行/截断 + 输出历史 JSON/容量 80/异常中断/损坏容错） |
| **构建** | Ninja Release 通过；干净 PATH 的 MinGW Makefiles（模拟 Qt Creator）configure/build/CTest 3/3 通过 |
| **1D 采集页** | 固定 4 卡、无自定义入口；实时采集约 29.9 fps、抓屏约 12 ms、丢帧 0（见本地性能/日志页截图与日志）；最小 1120×760 实测可用 |
| **1D 性能页** | 12 项全部列于左侧并可滚动；11 项真实数据 + 队列深度“后续”空态；拖拽（合成鼠标验证）、上移/下移/置顶/恢复默认、重启顺序保留、选中项跟随、高亮滑动中间帧验证；窗口统计与图窗口口径一致 |
| **1D 录制中切页** | 采集页开始本地录制 → 性能页继续；顶栏「停止输出」结束（12.75 s / 368 帧 / 4,375,771 B 写入历史）；预览继续 |
| **1D 日志页** | 真实 `capture.log` 尾随；警告 4/565、搜索 `RTMP` 9/567；自动跟随/筛选/重新加载/打开/清空视图已接线 |
| **1D 输出页** | 真实历史：本地 790 帧/26.86s/2,250,268 B、RTMP 395 帧/13.25s/fileBytes=0、新增本地 368 帧/12.75s/4,375,771 B；重启后仍显示；进行中行实时刷新；摘要/筛选/打开/复制已接线 |
| **1C 后端回归（Lead 最终构建）** | 本地音视频 5 s（1000×700/30 fps）：151 帧、388 包、728,604 B、5.055 s，H.264+AAC，解码 exit 0，丢帧 0；RTMP 8 s（`verify_1d`）：242 帧、620 包，MediaMTX API ready、tracks=H264+MPEG-4 Audio，RTSP 读 H.264+AAC，停推后 items=0 |
| **独立包（最简 PATH）** | 本地 4 s：122 帧、313 包、1,092,437 B、4.074 s，H.264+AAC，解码 exit 0；RTMP 6 s：183 帧、470 包，API ready，RTSP H.264+AAC，停推后 items=0；使用包内 Qt/FFmpeg/MediaMTX |
| **阶段 2 原路径 HLS** | ffprobe 读出 H264 + AAC；`hlsVariant: lowLatency`，hls.js 1.7.5 以 LL-HLS 播放成功；真实静态页跨源（8081→8888/8889）无 CORS/LNA 错误 |
| **阶段 2 原路径 WHEP** | HTTP 201 但 MediaMTX 日志 `skipping track 2 (MPEG-4 Audio)`，只读 1 track H264；页面有视频、无 inbound audio（音轨 muted）→ **原路径 WHEP 仅视频** |
| **阶段 2 边车** | `go vet` + `go test` 6 包通过（44 测试函数）；live：`room_s2sidecar`（H264+AAC）→ 自动 FFmpeg → `webrtc_s2sidecar` ready H264+Opus；ffprobe 视频 copy、音频 opus 48k/2ch；停源回收、强杀后 2s/4s 重试、无音频源跳过、真实 CTRL_BREAK 优雅退出回收、allowlist 隔离 |
| **阶段 2 观看页** | Edge 159 headless + 真实 MediaMTX：**68/68** 断言；WHEP 201→出帧 1.48s、音频入站/非静音、DELETE 200；HLS 回退 3.15s；WHEP 中断→HLS 13.5s；停源“媒体已中断”0.96s；离线 0.27s、重试 2.29s；原路径 WHEP 仅视频并标注“未检测到音频”；pageErrors=0 |
| **阶段 2 延迟初测** | 同机“屏幕→观看页截图法”（时钟源 640×360→headless 采集 30fps→RTMP→边车/LL-HLS→观看页，本地静态服务，Edge 159 headless）：WHEP 8 样本中位数 **192 ms**（163–227 ms）；HLS 8 样本中位数 **1026 ms**（1019–1052 ms）；HLS 高约 834 ms。方法/不确定度见本地验收（读数毫秒级，单次约 ±1 帧 33ms；非 glass-to-glass/手机拍屏，不是 SLA） |
| **阶段 2 录制开关** | `run-mediamtx.ps1 -Record` 生成临时配置启用 MediaMTX 内置录制；8s 合成源 → fMP4 H.264+AAC 8.009 s / 2,136,038 B，ffprobe 成功；录制日志、停止清理、恢复普通实例均验证 |
| **1C 历史数据（保留）** | 本地 10 s：302 帧 + 473 AAC 包、1,684,116 B、10.090 s；RTMP 12 s：361 帧、927 包；仅视频 4 s；错误路径/exit 2；详见本地 `docs/acceptance/phase-1c.md` |
| **1B/1A 历史数据（保留）** | 区域 1000×700/30 fps → 29.98 fps；全屏 30 fps → 26.77 fps；60 fps 目标 → 53.89 fps；1A 仅预览全屏 27.29 fps、区域 30/60/120 → 29.99/58.08/89.67 fps |

完整命令、日志摘录、原始样本、打包 SHA、未验证项见本地 `docs/acceptance/phase-2.md`（阶段 2）与 `docs/acceptance/phase-1d.md`、`docs/acceptance/phase-1c.md`（均未同步到仓库）。以上为本机实测（同机有其它桌面程序/负载），延迟为截图法初测，不是产品指标承诺或 SLA。阶段 2 证据索引：`docs/acceptance/phase-2-*`（观看页关键截图、延迟时钟拼图、录制测试文件、边车/MediaMTX 日志摘录等）。

### 已知限制与待手测

- **麦克风测试近乎静音**：AAC 轨/时间戳成立，但听感唇音同步仍需用有效人声复测；界面显示真实低电平。
- **采集页实时预览+指标的干净截图未交付**（空态图代替；原因见上）；实时指标在性能/日志/输出页可见。
- 性能页 12 项在 1320×900 下需要滚动（设计如此）；**拖出视口自动滚动、拖拽松手落自身等边界**、`Alt+↑/↓/Home`、日志“错误”筛选/不可读文件/清空视图、输出页打开/复制按钮未全部逐项手测（代码已接线）。
- **RTMP 没有自动重连/退避/中途恢复**；推流中途 MediaMTX 重启/网络断未测（阶段 2 只验证了边车的发现/回收/重试与观看页回退，采集端推流本身仍未做重连）。
- **阶段 2 观看链路限制**：尚未接信令（无 host 在线状态/WS 重连/Token/指令，阶段 3）；观看页只用固定房间参数；仅本机 `127.0.0.1`、无 STUN/TURN、仅 Edge/Chromium 验证，HTTPS 页面/显式媒体 URL 注入未做；MediaMTX 本地匿名 publish/read、CORS `*`，仅演示用。**原路径 WHEP 仅视频**，带音频 WebRTC 必须走边车派生 `webrtc_<id>`；HLS 回退用原路径 AAC（LL-HLS）。WHEP 播放中派生路径中断后回退 HLS 约 10–13.5 s（当前宽限值；期间有明确“连接中断”提示）。自动播放被拦截的「继续播放」分支未在无头测试中触发；移动端断点未做视觉验收。
- **阶段 2 边车/音视频限制**：边车只在本机用合成源验证；FFmpeg stderr 有 timestamp/backpressure warning（如 `Timestamps are unset in a packet for stream 0`、`Queue input is backward in time`），音轨/播放成立但无法据此宣称 A/V 同步或听感；音频仅验证到 RTP 入站/浏览器解码/音轨非静音，未做人耳/声卡输出验证。强杀边车进程本身不会回收 FFmpeg（未做 Job Object），需 Ctrl+C/CTRL_BREAK/`-max-runtime` 优雅退出。未验证真实 MediaMTX 重启/API 失败/运行中失去音频（单测覆盖部分）；`SIDECAR_ROOM_ALLOWLIST` 仅用于隔离，默认空按全部 `room_*` 处理。
- 全屏 30 fps 加编码约 26.8–28.2 fps；区域 1000×700 可达约 30 fps；60 fps 目标历史约 53.9 fps；120 fps 编码路径未复测。
- 本地 FLV 为 VFR，FFmpeg 收尾可能提示 `Failed to update header with correct duration/filesize`；文件可播放、时长正确、解码 exit 0。
- 最终包 GUI 的鼠标逐页点测未由 Lead 重跑（页面自测在 `build-ui` 完成；最终源复跑 CTest、干净环境构建与包内 headless/RTMP）。Qt Creator 前台未重建 1D。
- 旧问题：**GamePP/游戏加加覆盖层注入 `GPP64.dll` 会在启动几秒后导致 APPCRASH**（2026-12-27 再次确认：事件日志出错模块 `GPP64.dll`；关闭 GamePP 后 Qt Creator 构建与独立包均正常启动/退出）；先运行 `scripts/stop-gamepp-overlay.ps1` 或退出游戏加加，详见“方式三”下的排查说明。其余旧问题：Qt 自带 `avcodec-61.dll` 缺 libx264（已用 exe 同目录 Gyan FFmpeg 解决）；代理会话写 Videos/Downloads/Temp 被拒（默认写应用数据目录）；QSettings 注册表 AccessError（界面配置改 `ui.ini`）。

### 测试范围与节奏

- **必要且完成**：3 个单测目标；1C 后端本地/RTMP 回归；性能页 12 项与排序/持久化；日志尾随/筛选/搜索；输出历史与重启；录制中切页与全局停止；最小尺寸；干净环境构建；打包后独立运行验证。
- **未继续扩大的探索性验证**：拖拽滚动边界、全部按钮逐一点击、Alt 快捷键、全部日志筛选/错误路径的自动化；已接线，交给你手测。不再对视觉细节做无限穷举。

## 目标架构（阶段 4 完成态）

```mermaid
flowchart LR
  C["capture-client（自研编排）<br/>GDI 采集 · 多页界面 · H.264/AAC<br/>本地 FLV / RTMP 推流"] -->|RTMP :1935 · room_<id>| M["MediaMTX（集成）<br/>RTMP/RTSP/WHEP/HLS"]
  M -->|RTSP :8554 · room_<id>| S["transcoder-sidecar（自研编排）<br/>FFmpeg：H.264 copy + AAC→Opus"]
  S -->|RTSP 发布 · webrtc_<id>| M
  M -->|WHEP :8889 · webrtc_<id>| V["web-viewer（自写 JS）<br/>WHEP 优先 / HLS 回退"]
  M -->|HLS :8888 · room_<id>| V
  C -.->|WS/HTTP :8080| G["signaling（自研）<br/>Token · 心跳 · 房间 · 指令"]
  V -.->|WS/HTTP :8080| G
  classDef self fill:#dbeafe,stroke:#2563eb,color:#0f172a
  classDef integ fill:#ffedd5,stroke:#d97706,color:#0f172a
  class C,S,G,V self
  class M integ
```

**当前实际状态**：采集端 1A–1D 与 0.4.2 修复已落地；MediaMTX 原路径 RTMP/RTSP/HLS 与 WHEP 行为、Go 边车（`webrtc_<id>` 派生路径 H.264+Opus）、静态观看页、MediaMTX CORS/ICE/LL-HLS/内置录制开关均已实现并本地实测；WHEP/HLS 端到端延迟已做截图法初测。阶段 3（Go 信令与采集端/观看页控制面接入）与阶段 4（Docker Compose、定稿）未实现。WHEP/HLS/RTMP/RTSP 的协议实现与媒体路由仍归 MediaMTX，自研部分是边车编排、观看页 JS 与验收工具。

**为什么边车走 RTSP 派生路径？** RTMP 音轨是 AAC，WHEP/WebRTC 需要 Opus，MediaMTX 只做协议路由/封装转换、不做转码。边车从 `room_<id>` 拉 RTSP，视频直通，只转音频，再发布到 `webrtc_<id>`；WHEP 看派生路径，HLS 回退仍看原路径（AAC）。详细推导见本地 `docs/architecture.md`（未同步到仓库）。

## 自研与集成边界

| 自研 | 集成 |
|---|---|
| C++/Qt 采集端：GDI 采集线程、区域选择、预览最新帧槽、采样时间戳、有界队列、PTS/共享 epoch、音频采集编排、AAC 编码编排、按 DTS 交错、编码/封装线程、停止冲刷、本地/RTMP 输出、状态机、多页界面、性能滑动动画与自定义排序、日志尾随与输出历史数据层、指标口径、headless 验收 | Qt 6（Widgets/Multimedia）、FFmpeg 库（libavformat/libavcodec/libavutil/libswscale；**libx264、AAC 编码器、FLV 封装器、RTMP 协议**）、Windows GDI/Win32 API |
| Go 信令、Token、心跳、房间/会话、指令、静态页托管（阶段 3） | Go 标准库、`gorilla/websocket`（阶段 3） |
| Go 边车：路径发现、FFmpeg 进程生命周期、重试、日志（阶段 2 已实现） | FFmpeg CLI、libopus、MediaMTX RTSP/API |
| 观看页 JS 逻辑：WHEP、HLS 回退、状态（阶段 2 已实现；阶段 3 接信令） | 浏览器 WebRTC、hls.js 1.7.5（vendored） |
| CMake、脚本、MediaMTX 配置（非 MediaMTX 本体）、验收/面试文档、界面设计（参考 Argus 信息架构，不抄品牌/代码） | **MediaMTX**（媒体服务器）、MediaMTX 录制开关（阶段 2 已验证） |

- MediaMTX 不是自研；HLS/WHEP/RTMP/RTSP 的协议实现与媒体路由归它。
- H.264/AAC 编码器与 FLV/RTMP 封装传输是 FFmpeg 的；自研的是采集、队列、PTS、交错、线程/停机编排、输出交互、数据层、界面与验收工具。
- 界面由独立 UI 子 agent 读参考图先出方案再实现并自测，Lead 审阅/修复/回归/文档/打包；数据层由 Lead 在子 agent 基础上修复并接入测试。
- 阶段 2 的边车与观看页分别由实现子代理完成并自测；Lead 复核构建/单测、手工 FFmpeg 与浏览器探针、MediaMTX 录制开关、端到端延迟初测与集成验收；本地验收/架构/面试文档由文档子代理整理，Lead 复核。
- Token 只保护控制面（阶段 3）；当前 MediaMTX 本地配置匿名 publish/read、API 仅 localhost，媒体地址没有 Token 保护。

## 目录

```text
LabBeam/
├─ capture-client/        # C++17/Qt 6 采集推流端（1A+1B+1C+1D 已实现）
│  ├─ src/ui/             # 多页壳、性能/日志/输出/关于页面、自绘图表/控件、主题与指标
│  ├─ src/logtail.*       # 日志解析与尾随（1D）
│  ├─ src/outputhistory.* # 输出会话历史 JSON 持久化（1D）
│  └─ tests/              # test_core、test_metrics、test_state
├─ signaling/             # Go 信令（阶段 3 规划）
├─ transcoder-sidecar/    # Go 转码边车（阶段 2 已实现）
├─ web-viewer/            # 静态观看页（阶段 2 已实现；阶段 3 接信令）
├─ deploy/                # MediaMTX 配置（1C/2 已用）/ Docker Compose（阶段 4）
├─ scripts/               # 构建、打包、MediaMTX 启停、边车构建、观看页本地服务
├─ docs/                  # 架构、面试、验收、工具（本地保留，未同步）
├─ dist/                  # 本地打包产物（git 忽略，未同步）
├─ capture-client/build/  # 命令行构建产物（git 忽略）
└─ .tools/                # Go / MediaMTX 等本机工具与下载（git 忽略）
```

## 工程约定

- **git 提交信息用中文**；按功能拆分提交，不把多类功能塞进一个大提交。技术标识/API/文件路径保留英文。
- **文档与代码注释用中文描述**；协议名、API、字段、命令、日志与用户可见字符串保留英文。
- **数据诚实**：只写测到的；未测写“未测”；不伪造延迟/码率/波形/音画同步/历史；队列深度不可得就标“后续”空态，不估算。
- **截图隐私**：UI 预览使用自绘品牌图或空态，不截真实桌面；含桌面内容的调试图/测试 FLV 验收后删除；测试历史/配置清理后再交付。性能页动画 GIF 是“切换前/中间帧/落位”合成示意，不冒充连续录屏。
- **验证节奏**：必要验收（单测、端到端真数据、错误路径、持久化、打包）必须做；视觉/交互做关键冒烟，不做无限穷举。

## 文档（本地保留，未同步到仓库）

以下文档与验收截图仅保留在本机 `docs/` 与各模块目录中，不随仓库同步：

- `docs/architecture.md`：目标架构、数据流、线程/队列/PTS/音视频交错、MediaMTX 集成、边车/信令设计、失败行为、1D 界面/数据层、阶段 2 as-built 与决策记录、自研/集成边界
- `docs/interview.md`：3 分钟讲稿、60 秒版本、Q1–Q10 与追问、踩坑清单、简历措辞（已补阶段 2 边车/观看页与延迟实测）
- `docs/acceptance/phase-2.md`：**当前阶段**验收：原路径 HLS/WHEP、边车、观看页 68/68、录制开关、WHEP/HLS 延迟初测、未验证项
- `docs/acceptance/phase-1d.md`：1D 多页工作台验收、排序/动画、数据层、截图、回归、打包与手测（历史；含 0.4.1/0.4.2 追加）
- `docs/acceptance/phase-1c.md`：1C 音频/RTMP/MediaMTX 与旧界面验收（历史；界面已在 1D 重构）
- `docs/acceptance/phase-1b.md` / `docs/acceptance/phase-1a.md` / `docs/acceptance/phase-0.md`：历史验收
- `docs/tooling.md`：自测方式、窗口消息/无窗口模式与 Cua Driver 保留选项
- 模块说明：`capture-client/README.md`、`deploy/README.md`、`signaling/README.md`、`transcoder-sidecar/README.md`、`web-viewer/README.md`

## 后续路线

| 阶段 | 内容 | 状态 |
|---|---|---|
| 1A | 采集 + 预览 + 打包/Qt Creator 入口 | **已实现；你已手测通过** |
| 1B | H.264、有界队列、PTS、本地 FLV、录制入口 | **已实现并自测；功能已被 1C/1D 覆盖** |
| 1C | AAC 音频、音视频交错、RTMP 推流、MediaMTX ingest | **后端已实测；旧界面已被 1D 替换，待你手测新界面下的录制/推流** |
| 1D | Argus 风格多页工作台；固定 4 卡；性能页 12 项全部指标 + 拖拽/按钮排序 + 滑动动画；日志尾随、输出历史 | **已实现并内部/包内自测；待你手测确认** |
| 2 | MediaMTX 原路径 HLS/WHEP 验证、Go 边车 AAC→Opus、RTSP 派生路径、观看页、延迟初测、MediaMTX 录制开关/CORS/ICE | **已实现并本地实测；待你手测确认**（WHEP 原路径仅视频；边车/观看页/录制/延迟证据见验收与阶段 2 表格） |
| 3 | Go 信令 + 采集端/观看页接入 + 断线测试 | 下一步 |
| 4 | Docker Compose、README/架构/面试定稿、8 问自测 | 待做 |

**下一步（阶段 3）**：Go 信令（`POST /api/register`、WebSocket 鉴权/心跳、房间/会话、指令、静态页托管）+ 采集端/观看页接入 + 断线测试；字段在阶段 3 开始前冻结，观看页静态文件可直接由信令托管。Go 已安装到 `.tools/go`。Docker/WSL 仍未安装，阶段 4 再决定。

## 说明

- 本机已安装 FFmpeg 7.1.1（含 libopus）、Go 1.27.5、MediaMTX v1.23.0、Node.js 24、Edge 159；**未安装** Docker/WSL2。Compose 未在本机验证前不会写成“已验证”。
- 阶段 3/4 未实现与阶段 2 未验证项：Go 信令与 Token/房间控制面、采集端与观看页的信令接入、断线/重连测试、STUN/TURN 与跨机、HTTPS/显式媒体 URL 注入、人耳听感与 A/V 同步、Docker Compose；阶段 3/4 再做。阶段 2 延迟为初测，不要当作产品 SLA。原路径 WHEP 仅视频，不能拿它当带音频 WebRTC 的证据。
- 本轮测试数据与历史已清理：采集端测试 FLV、`output-history.json`、`ui.ini` 删除、`capture.log` 保留；MediaMTX 测试源/路径、录制测试文件、时钟窗口、本地静态服务/边车测试进程均已清理（验收结束时 MediaMTX 恢复普通配置、paths 空；本轮 `-Record` 测试 8 s 文件仅留证据副本到本地 `docs/acceptance/`）。首次启动采集端仍为默认排序、空输出历史。
- 桌面操作能力只用于自测；阶段 2 使用 Playwright headless Edge、定向窗口消息/PrintWindow 与受控时钟窗口，未长期占用真实键鼠；Cua Driver 仍是保留选项，不接 MCP，不是运行依赖。
- 旧包 `0.4.1-stage1d`、`0.4.0-stage1d`、`0.3.0-stage1c`、`0.2.0-stage1b`、`0.1.0-stage1a` 保留为历史；采集端当前请用 `LabBeamCapture-0.4.2-stage1d`。`0.4.2` 相对 `0.4.1` 的改动仅增加预览中更换采集范围（移除重复的「框选区域…」按钮、「选定区域」成为唯一入口、打开选区先暂停预览并在选完/取消后恢复、点「主屏全屏」立即切回并继续预览；录制/推流中仍禁用）；采集/录制/推流逻辑未改。**阶段 2 未重打采集端独立包**：边车（Go 源码 + `scripts/build-sidecar.ps1`）与观看页（静态文件 + `scripts/serve-web-viewer.ps1`）从仓库运行，阶段 4 再由 Compose/统一打包收口。
