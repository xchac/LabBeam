<#
.概要
    把构建好的 LabBeamCapture.exe 与 Qt 插件、MinGW 运行时、FFmpeg 运行时和
    集成的 MediaMTX v1.23.0 一起打包，生成可在这台机器上双击运行的独立包。

.说明
    先运行 scripts/build-capture.ps1 完成 Release 构建。产物写入
    dist/LabBeamCapture-0.4.2-stage1d/ 并压缩为同名 zip。
    包含 Qt/MinGW/FFmpeg 运行时，以及集成的 MediaMTX v1.23.0 运行时（exe + 配置），
    因此可以直接在包内测试本地 RTMP ingest。
    dist/ 有意被 git 忽略：它是本机交付产物，不是源码。
#>
[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt\6.11.1\mingw_64',
    [string]$MingwBin = 'C:\Qt\Tools\mingw1310_64\bin',
    [string]$FfmpegRoot = '',
    [string]$MediaMtxRoot = ''
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $repoRoot 'capture-client'
$buildDir = Join-Path $sourceDir 'build'
$exeSource = Join-Path $buildDir 'LabBeamCapture.exe'

if (-not (Test-Path -LiteralPath $exeSource)) {
    throw "LabBeamCapture.exe not found. Run: pwsh -File scripts/build-capture.ps1"
}
$windeployqt = Join-Path $QtRoot 'bin\windeployqt.exe'
if (-not (Test-Path -LiteralPath $windeployqt)) {
    throw "windeployqt not found: $windeployqt"
}

# 定位 FFmpeg 共享构建；其运行时 DLL 必须放在 exe 旁边，
# 避免加载 Qt 自带的 avcodec-61.dll（缺少 libx264）。
if (-not $FfmpegRoot) {
    if ($env:FFMPEG_ROOT) {
        $FfmpegRoot = $env:FFMPEG_ROOT
    } else {
        $ffmpegCmd = Get-Command ffmpeg -ErrorAction SilentlyContinue
        if ($ffmpegCmd) {
            $FfmpegRoot = Split-Path (Split-Path $ffmpegCmd.Source -Parent) -Parent
        }
    }
}
if (-not $FfmpegRoot) {
    $candidate = Get-ChildItem -Path "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Gyan.FFmpeg.Shared_*\ffmpeg-*\bin\ffmpeg.exe" -ErrorAction SilentlyContinue | Sort-Object FullName | Select-Object -Last 1
    if ($candidate) {
        $FfmpegRoot = Split-Path (Split-Path $candidate.FullName -Parent) -Parent
    }
}
if (-not $FfmpegRoot -or -not (Test-Path -LiteralPath (Join-Path $FfmpegRoot 'bin\avcodec-61.dll'))) {
    throw "FFmpeg runtime not found. Pass -FfmpegRoot <root with bin/avcodec-61.dll> or set FFMPEG_ROOT."
}
$ffmpegBin = Join-Path $FfmpegRoot 'bin'

# MediaMTX 是集成的第三方媒体服务器（MIT）。打包本机 v1.23.0 运行时与配置，
# 使 RTMP 测试不依赖仓库里的 .tools 目录。
if (-not $MediaMtxRoot) {
    $MediaMtxRoot = Join-Path $repoRoot '.tools\mediamtx-v1.23.0'
}
$mediaMtxExe = Join-Path $MediaMtxRoot 'mediamtx.exe'
$mediaMtxConfigSource = Join-Path $repoRoot 'deploy\mediamtx\mediamtx.yml'
if (-not (Test-Path -LiteralPath $mediaMtxExe)) {
    throw "MediaMTX v1.23.0 not found at $mediaMtxExe. Install it under .tools/mediamtx-v1.23.0 or pass -MediaMtxRoot."
}
if (-not (Test-Path -LiteralPath $mediaMtxConfigSource)) {
    throw "MediaMTX config not found: $mediaMtxConfigSource"
}

$distRoot = Join-Path $repoRoot 'dist'
$packageName = 'LabBeamCapture-0.4.2-stage1d'
$packageDir = Join-Path $distRoot $packageName

# 安全限制：只允许删除本仓库 dist/ 下已知的包目录。
$resolvedDistRoot = [System.IO.Path]::GetFullPath($distRoot) + [System.IO.Path]::DirectorySeparatorChar
$resolvedPackage = [System.IO.Path]::GetFullPath($packageDir)
if (-not $resolvedPackage.StartsWith($resolvedDistRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to clean an unexpected package path: $resolvedPackage"
}
if (Test-Path -LiteralPath $packageDir) {
    Remove-Item -LiteralPath $packageDir -Recurse -Force
}
New-Item -ItemType Directory -Path $packageDir -Force | Out-Null

Copy-Item -LiteralPath $exeSource -Destination (Join-Path $packageDir 'LabBeamCapture.exe')

$env:PATH = "$MingwBin;$QtRoot\bin;" + $env:PATH

Write-Host 'Deploying Qt runtime with windeployqt...'
$deployOutput = & $windeployqt --release --no-translations --dir $packageDir (Join-Path $packageDir 'LabBeamCapture.exe') 2>&1
$deployOutput | ForEach-Object { $_ }
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed with exit code $LASTEXITCODE"
}

# windeployqt 只复制 Qt DLL 与插件；MinGW 编译器运行时不是 Qt 组件，
# 需要显式复制到 exe 旁边。
foreach ($dllName in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    $source = Join-Path $MingwBin $dllName
    if (Test-Path -LiteralPath $source) {
        Copy-Item -LiteralPath $source -Destination (Join-Path $packageDir $dllName) -Force
    } else {
        Write-Warning "MinGW runtime DLL not found, package may fail to start: $source"
    }
}

# H.264/AAC/FLV/RTMP 管线使用的 FFmpeg 运行时。放在 windeployqt 之后复制，
# 让带 libx264/AAC 的 avcodec 覆盖任何同名的 Qt FFmpeg DLL。
$ffmpegDllPatterns = @('avcodec-*.dll', 'avformat-*.dll', 'avutil-*.dll', 'swscale-*.dll', 'swresample-*.dll')
$ffmpegCopied = 0
foreach ($pattern in $ffmpegDllPatterns) {
    foreach ($dll in (Get-ChildItem -LiteralPath $ffmpegBin -Filter $pattern -ErrorAction Stop)) {
        Copy-Item -LiteralPath $dll.FullName -Destination (Join-Path $packageDir $dll.Name) -Force
        $ffmpegCopied++
    }
}
if ($ffmpegCopied -lt 5) {
    throw "Expected at least 5 FFmpeg runtime DLLs, copied $ffmpegCopied from $ffmpegBin"
}
Write-Host "Copied $ffmpegCopied FFmpeg runtime DLL(s) from $ffmpegBin"

# 打包集成的 MediaMTX 运行时与 LabBeam 的最小配置。
$mediaMtxDir = Join-Path $packageDir 'mediamtx'
New-Item -ItemType Directory -Path $mediaMtxDir -Force | Out-Null
Copy-Item -LiteralPath $mediaMtxExe -Destination (Join-Path $mediaMtxDir 'mediamtx.exe') -Force
Copy-Item -LiteralPath $mediaMtxConfigSource -Destination (Join-Path $mediaMtxDir 'mediamtx.yml') -Force
$mediaMtxLicense = Join-Path $MediaMtxRoot 'LICENSE'
if (Test-Path -LiteralPath $mediaMtxLicense) {
    Copy-Item -LiteralPath $mediaMtxLicense -Destination (Join-Path $mediaMtxDir 'LICENSE') -Force
}
Write-Host "Copied MediaMTX runtime + config from $MediaMtxRoot"

$runCommand = @'
@echo off
setlocal
cd /d "%~dp0"
start "" "LabBeamCapture.exe" %*
'@
Set-Content -LiteralPath (Join-Path $packageDir 'run-capture.cmd') -Value $runCommand -Encoding ascii
Set-Content -LiteralPath (Join-Path $packageDir '启动LabBeam.cmd') -Value $runCommand -Encoding ascii
Set-Content -LiteralPath (Join-Path $packageDir '启动采集预览.cmd') -Value $runCommand -Encoding ascii

$mediaMtxCommand = @'
@echo off
setlocal
cd /d "%~dp0"
start "LabBeam MediaMTX" /D "%~dp0mediamtx" "mediamtx.exe" "mediamtx.yml"
'@
Set-Content -LiteralPath (Join-Path $packageDir '启动MediaMTX.cmd') -Value $mediaMtxCommand -Encoding ascii

$allCommand = @'
@echo off
setlocal
cd /d "%~dp0"
start "LabBeam MediaMTX" /D "%~dp0mediamtx" "mediamtx.exe" "mediamtx.yml"
timeout /t 2 /nobreak >nul
start "" "LabBeamCapture.exe" %*
'@
Set-Content -LiteralPath (Join-Path $packageDir '启动全套.cmd') -Value $allCommand -Encoding ascii

$readme = @'
LabBeam 采集 / 录制 / RTMP 推流（阶段 1D 多页工作台）— 独立运行包
====================================================================

一、快速启动
  A. 只做本地 FLV 录制（不需要 MediaMTX）：
     双击「启动LabBeam.cmd」（或 run-capture.cmd；兼容名称：启动采集预览.cmd）。
  B. 做 RTMP 推流（本机 MediaMTX）：
     双击「启动全套.cmd」——先启动包内 MediaMTX（弹出日志窗口），约 2 秒后再启动 LabBeam。
     也可以先双击「启动MediaMTX.cmd」，再双击「启动LabBeam.cmd」。
     MediaMTX 窗口关闭即停止服务器；若 1935/8554/8888/8889/9997 端口被占用，先停掉占用程序。
     在本机 MediaMTX 方案里，推流地址为 rtmp://127.0.0.1:1935/room_<房间号>。
  C. 启动后自动抓主屏并显示预览；预览中可切换采集范围（帧率仍须停止后修改）；
     录制/推流中禁用范围切换，停止输出后可改。
  D. 采集页可「开始预览」；「开始录制 FLV」或「开始推流」会自动启动预览。

二、界面（阶段 1D 多页工作台，参考桌面系统监控软件的信息架构）
  顶部：自绘无边框标题栏，与页面背景同色；最左为软件图标 + LabBeam + “采集工作台” + 阶段徽标；
        右侧为全局 LIVE/IDLE、录制/推流胶囊、全局「停止输出」以及最小化 / 最大化(还原) / 关闭按钮；
        下面为页面标签「采集 / 性能 / 输出 / 日志 / 关于」（选中下划线滑动动画）；
        底部状态栏：版本、目标帧率、输出规格、每 1 秒采样、日志路径。
        标题栏可拖动，双击最大化/还原，窗口边缘可缩放；保留系统圆角/描边（DWM）与任务栏品牌图标。
  采集页：固定 4 张核心指标卡——实测帧率、输出码率、抓屏耗时、丢帧（主页面不再提供卡片自选/隐藏；
        自定义能力移到性能页排序）。左侧实时预览，右侧「画面 / 输出 / 控制」；阶段 1C 的采集、麦克风、
        AAC、本地 FLV、RTMP/MediaMTX、--no-audio 等行为保持不变；区域选择交互更新如下：
        - 预览中可直接更换采集范围：点击「选定区域」会先暂停预览并打开框选，选完自动按新区域恢复预览；
          Esc/取消恢复原模式和预览。
        - 预览中点击「主屏全屏」立即切回全屏并继续预览。
        - 原「框选区域…」按钮已移除；「选定区域」既是模式也是唯一入口，已激活时再次点击可重新框选。
        - 录制/推流进行中仍禁用范围切换；停止输出后可改。
  性能页：左侧列出全部 12 项指标（实测帧率、输出码率、抓屏耗时、丢帧、输出时长、已编码帧数、已抓帧数、
        抓屏失败、采集分辨率、目标帧率、音频电平、队列深度）；紧凑行 + 滚动，选中项始终可见。
        - 每行左侧有拖拽手柄「⠿」，按住拖动可自定义顺序；选中行可在列表上方用「上移 / 下移 / 置顶」调整，
          另有「恢复默认」；快捷键 Alt+↑ / Alt+↓ / Alt+Home。
        - 顺序持久化到 ui.ini 的 ui/performanceOrder，重启保留；日志写 Performance order: ...；
          选中项按 id 跟随，不因重排丢失；高亮指示条用 QPropertyAnimation 垂直滑动。
        - 右侧：对象标题、概览/详情切换、60 秒大图（网格/坐标/目标线/图例/空态）、窗口统计
          （窗口平均/峰值/最低/最高等，按实际窗口标注）、口径说明与完整计数器。
        - 分辨率用 16:9 Aspect 占位、目标帧率用标尺占位、队列深度为“后续接入/暂不可用”空态；
          无数据或停止后显示“—”/“上次”，不估算、不造假。
  输出页：真实输出会话历史（本地 FLV 与 RTMP 推流）。摘要（次数、累计时长、写出负载、文件大小、失败/中断）、
        类型筛选、进行中行实时刷新；支持打开文件、打开文件夹、复制路径/地址；不删除任何输出文件。
        历史保存在 output-history.json（最多 80 条）；重启后仍显示；上次未正常结束的会话加载时标为「异常中断」。
        RTMP 会话 fileBytes 恒为 0，不把本地文件大小当作成功条件。
  日志页：读取真实 capture.log；启动加载最近 400 行后每 400ms 尾随；级别筛选（全部/信息/警告/错误）、搜索、
        自动跟随、重新加载、打开日志文件/所在文件夹、清空视图（仅清显示，不改日志文件）；显示条目数、路径；
        续行/无效时间戳按原文显示；空文件/读取失败有空态；最多缓存 2000 条。
  关于页：版本 0.4.2 / 阶段 1D、自研与集成边界、Qt/FFmpeg/MediaMTX 环境、日志/配置/历史/录制目录、常用命令行。
  错误：顶部内联 InfoBar（不弹 QMessageBox、不抢焦点），同时写 capture.log（UI error: ...）。
  说明：录制/推流期间可切换页面，采集与预览继续；顶栏「停止输出」可随时结束当前输出并写入历史，预览不中断。
        页面切换：顶部标签下划线水平滑动约 200ms；性能页左侧高亮垂直滑动约 240ms（OutCubic）；支持快速连续切换。

三、本机已验证（2026-12-27，Release；真实采样/日志/ffprobe）
  - 单元测试 CTest 3/3：core_tests（队列/PTS/等待后丢弃/共享 epoch）、ui_logic_tests（指标口径 + EMA/窗口 +
    性能排序归一化/持久化 + 音频状态）、state_tests（日志解析/尾随/半行/截断 + 输出历史 JSON/容量 80/损坏容错/
    异常中断恢复）。构建：Ninja Release 与干净 PATH 的 MinGW Makefiles（模拟 Qt Creator）均通过。
  - 1C 后端回归（Lead 最终构建）：本地音视频 5 s（1000×700/30 fps，麦克风开）151 帧、388 包、728,604 B、
    5.055 s，H.264 + AAC 48 kHz stereo，音视频解码 exit 0，丢帧 0；RTMP 8 s（room_verify_1d）242 帧、620 包，
    MediaMTX API ready、tracks=H264,MPEG-4 Audio，RTSP 读出 H.264+AAC，停推后 API items=0。MediaMTX v1.23.0。
  - 1C 历史数据仍成立：本地 10 s（302 帧 + 473 AAC 包 / 1,684,116 B / 10.090 s）、RTMP 12 s（361 帧 / 927 包）、
    仅视频 4 s 等，详见仓库 docs/acceptance/phase-1c.md。
  - 1D 界面自测（子 agent 在独立构建目录；Lead build 复跑构建/测试）：录制中切到性能页录制继续，顶栏
    「停止输出」结束并写入历史（12.75 s / 368 帧 / 4,375,771 B）；RTMP 会话 395 帧 / 13.25 s / fileBytes=0；
    历史还含本地 790 帧 / 26.86 s / 2,250,268 B，重启后仍显示；拖拽重排（合成鼠标，capture/fps 交换）、
    上移/置顶/恢复默认、重启顺序保留、高亮动画中间帧、12 项内容（含队列空态）、日志尾随/筛选/搜索、
    输出历史持久化、最小 1120×760、InfoBar 路径均已验证。
  - 独立包运行验证：包内 exe 在收窄 PATH（仅系统目录）下完成本地音视频与 RTMP 推流验证，使用包内 Qt/FFmpeg/
    MediaMTX；详细数据与 SHA-256 见仓库 docs/acceptance/phase-1d.md §7。
  - 测试数据与历史会话已在交付前清理（AppData 中的测试录制文件与 output-history.json 不随包提供），
    首次启动是空历史；ui.ini 默认性能顺序为目录顺序。截图使用自绘品牌源或空态，不含真实桌面内容。

四、命令行参数（可选；GUI 双击不需要）
  LabBeamCapture.exe --fps 30|60|120
  LabBeamCapture.exe --region 100,100,1280,720   （物理像素 x,y,w,h）
  LabBeamCapture.exe --no-autostart
  LabBeamCapture.exe --no-audio                  （仅视频）
  LabBeamCapture.exe --record D:\videos\demo.flv  （GUI 预填本地输出路径）
  LabBeamCapture.exe --no-activate               （显示窗口但不抢前台焦点；验收用）
  # 无窗口 headless（不弹窗、不抢焦点）：
  LabBeamCapture.exe --headless --record F:\tmp\test.flv --duration 10 --region 0,0,1000,700 --fps 30
  LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --fps 30
    （--rtmp 接受房间号或完整 URL；与 --record 二选一；需要 MediaMTX 已在运行）
  --headless 成功条件：本地模式要求文件存在且写出视频包；RTMP 模式要求无错误且有视频包写出，不检查本地文件；
  退出码 0/1/2，详细字段见 capture.log。

五、限制与已知问题
  - 1C 限制仍在：全屏 2560×1440 目标 30 fps 加编码实测约 26.8–28.2 fps；区域 1000×700 可达约 30 fps；
    60 fps 目标历史约 53.9 fps；120 fps 编码路径未复测；RTMP 无自动重连/退避/中途恢复。
  - 麦克风测试时输入近乎静音（本地 10 s volumedetect mean≈-75 dB / max≈-40.3 dB）：AAC 轨存在，但听感音画同步
    仍需你用可听人声复测；界面显示真实电平，不造波形。
  - HLS/WHEP 观看端、Go 边车、信令、观看页与端到端延迟属于阶段 2–4；1C/1D 只验证 RTMP ingest/RTSP 回读/API。
  - 性能页 12 项在 1320×900 需滚动（设计如此）；拖拽到视口外自动滚动、拖拽过程中的部分边缘状态、Alt 快捷键、
    日志“错误”筛选与不可读文件、清空视图、输出页打开/复制按钮等未全部自动化/逐项手测（已接线）。
  - 采集页最终构建未保留“实时预览+指标”的干净截图：受控品牌源置顶在新一轮被系统拒绝，故交付截图用安全空态采集页；
    实时指标证据见性能/日志/输出页截图；没有把真实桌面内容写进交付物。
  - 本机由代理启动的进程向 Videos/Downloads/Temp 写入可能被拒（Permission denied）；本地输出默认在应用数据目录，
    可用「浏览…」选择其他可写目录；RTMP 不落盘。
  - 本地 FLV 收尾时 stderr 可能出现 `[flv] Failed to update header with correct duration/filesize`（VFR 提示）；
    文件可播放、ffprobe 时长正确、解码 exit 0。
  - MediaMTX 本地配置匿名 publish/read、API 仅 localhost；无 Token/RBAC/TLS；媒体 URL 不受保护。
  - 屏幕采集需要真实交互式桌面；锁屏、RDP 断开或无桌面会话时无法抓屏。未实现单实例限制。

六、第三方组件与许可
  - Qt 6.11.1（Widgets/Multimedia，LGPLv3，动态链接）
  - FFmpeg 7.1.1 完整共享构建（含 libx264、FFmpeg 原生 AAC、FLV/RTMP；GPL/LGPL 组件；动态链接；随包提供 DLL）
  - MediaMTX v1.23.0（MIT；集成媒体服务器；随包提供 exe/配置/LICENSE）
  - MinGW-w64 运行时
  自建：GDI 采集、最新帧槽、有界队列、PTS、音频采集/AAC 编码编排、音视频 DTS 交错、RTMP/本地输出编排、停机冲刷、
  Qt 多页界面与自绘组件、性能页滑动高亮/自定义排序、日志尾随与输出历史数据层、脚本与文档。
  H.264/AAC 编码器、FLV/RTMP 封装传输来自 FFmpeg；MediaMTX 的协议实现不是自研。

七、常见问题
  如果双击后 1–2 秒内窗口消失，或日志停在“Preview started”附近：
  本机 1A 测试发现 GamePP（游戏加加）覆盖层会注入 GPP64.dll 并偶发导致本程序崩溃。
  请先退出 GamePP / 关闭它的游戏内覆盖层，再直接双击 LabBeamCapture.exe 或本启动脚本。
  如仍复现，把 capture.log（路径见页脚/关于页）和发生时间发我。
  日志页读不到内容：确认页脚有日志路径、文件可读；点「重新加载」；文件不存在时页面会显示空态。
  输出页看不到历史：历史保存在应用数据目录的 output-history.json；首次运行为空，录制/推流结束并保存后会显示。
  性能页顺序乱了：列表上方「恢复默认」回目录顺序；或修正 ui.ini 的 ui/performanceOrder。
'@
Set-Content -LiteralPath (Join-Path $packageDir 'README.txt') -Value $readme -Encoding utf8

$zipPath = Join-Path $distRoot "$packageName.zip"
if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}
Compress-Archive -Path $packageDir -DestinationPath $zipPath -CompressionLevel Optimal -Force

Write-Host "Package directory: $packageDir"
Write-Host "Package zip:       $zipPath"
Write-Host 'Launch check (double-click equivalent):'
Write-Host "  Start-Process '$(Join-Path $packageDir 'LabBeamCapture.exe')'"
