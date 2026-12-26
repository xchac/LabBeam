<#
.概要
    把构建好的 LabBeamCapture.exe 与 Qt 插件、MinGW 运行时、FFmpeg 运行时和
    集成的 MediaMTX v1.23.0 一起打包，生成可在这台机器上双击运行的独立包。

.说明
    先运行 scripts/build-capture.ps1 完成 Release 构建。产物写入
    dist/LabBeamCapture-0.3.0-stage1c/ 并压缩为同名 zip。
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
$packageName = 'LabBeamCapture-0.3.0-stage1c'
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
LabBeam 采集 / 录制 / RTMP 推流（阶段 1C）— 独立运行包
========================================================

一、快速启动
  A. 只做本地 FLV 录制（不需要 MediaMTX）：
     双击「启动LabBeam.cmd」（或 run-capture.cmd；兼容名称：启动采集预览.cmd）。
  B. 做 RTMP 推流（本机 MediaMTX）：
     双击「启动全套.cmd」——它会先启动包内 MediaMTX（弹出一个日志窗口），等约 2 秒后再启动 LabBeam。
     也可以先双击「启动MediaMTX.cmd」，再双击「启动LabBeam.cmd」。
     MediaMTX 窗口关闭即停止服务器；若 1935/8554/8888/8889/9997 端口被占用，先停掉占用程序。
     在本机 MediaMTX 方案里，推流地址为 rtmp://127.0.0.1:1935/room_<房间号>。
  C. 启动后自动抓主屏并显示预览；停止状态下可改采集范围/帧率。

二、界面（阶段 1C 重做）
  - 顶栏：LabBeam 品牌、阶段徽标、「自定义」按钮。
  - 指标带：默认 4 张火花线卡——实测帧率、输出码率、抓屏耗时、丢帧；点「自定义」或右键卡片
    可勾选 1~8 张（其余候选：音频电平、输出时长、已编码帧数、已抓帧数、抓屏失败、分辨率、
    目标帧率等）。选择即时生效并保存在 QSettings（ui/metricCards）；「恢复默认」恢复 4 张。
  - 左侧：实时预览舞台（LIVE/IDLE/REC 标识、来源/分辨率/帧率）。
  - 右侧：画面（采集范围/框选/目标帧率）、输出（本地 FLV / RTMP 推流、路径或房间号/URL、
    麦克风开关 + 音频状态/电平）、控制（开始/停止预览、开始录制/推流与状态）；上部可滚动，
    控制固定底部。
  - 错误：改为顶部内联 InfoBar（不弹窗、不抢焦点）；日志仍写 capture.log。
  - 指标口径：帧率主值=最近 1 秒平滑（平均在副标题）；输出码率按已写出媒体负载字节估算，
    不含容器开销；丢帧=raw+pkt+pcm；未开始输出时码率/音频卡显示「—」；停止后保留上次值。
  - 麦克风：默认开（可用 --no-audio 关闭，开关状态会按命令行初值）。输出中开关/目标/路径禁用。
    若 QAudioSource 启动失败或设备不支持 48 kHz/立体声/Int16，会显示「麦克风不可用 · 仅视频」并继续视频；
    AAC 编码/封装失败会写 audio_error 并降级仅视频。设备：本机实测「麦克风 (KZ Acoustics M2)」。
  - 输出目标互斥：本地 FLV 或 RTMP 推流，不自动同时落盘和推流。RTMP 的房间号按
    rtmp://127.0.0.1:1935/room_<房间号> 解析（房间号 [A-Za-z0-9_-]{1,32}），也可填完整 rtmp(s):// URL。
  - 本地录制默认路径（可在界面修改）：
    C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv
    本地输出：H.264 Constrained Baseline 1280x720 + AAC LC 48 kHz stereo 128 kbps；按真实采样时间写 PTS
    （VFR）；停止预览/停止录制/关闭窗口先冲刷编码器并写 trailer。
  - RTMP 推流：同样的 H.264+AAC 通过 RTMP 推到 MediaMTX；停推后 MediaMTX 路径下线；连接失败会在
    InfoBar/日志报错（本机对不可达端口约 5 秒失败）。没有自动重连/退避。
  - 阶段 1C 尚未验收 HLS/WHEP 观看端与边车；MediaMTX 只作为集成媒体服务器做 RTMP ingest/RTSP 回读。

三、本机已验证（Release，2026-12-27；数据来自日志/ffprobe）
  - 本地音视频 10 s（1000x700，30 fps）：视频 302 帧、音频 473 包、总写出 775 包、丢帧 0；
    FLV 1,684,116 字节、时长 10.090 s；视频首 PTS 0.023 s、音频首 PTS 0.0 s；PTS/DTS 单调；
    视频 rawvideo 与音频 s16le 解码均 exit 0。
  - RTMP 12 s（room_labbeam_test，1000x700，30 fps）：客户端 exit 0；361 视频帧、566 音频包、
    927 包写出、丢帧 0；推流中 MediaMTX API：ready=true、tracks=H264,MPEG-4 Audio；
    RTSP ffprobe 读出 H.264 Constrained Baseline 1280x720 + AAC LC 48 kHz stereo；停推后 path 下线。
  - 仅视频（--no-audio，4 s，640x480）：121 帧/121 包，FLV 271,648 字节、4.008 s，只有视频轨。
  - 1B 的队列/PTS 单测、CMake 自动找 FFmpeg、干净 PATH 构建等在 1B 阶段已验证；1C 新增指标逻辑单测
    与界面/打包验证见仓库 docs/acceptance/phase-1c.md。
  - 麦克风测试时输入近乎静音（本地文件 volumedetect mean≈-75 dB、max≈-40.3 dB）：AAC 轨存在，
    但听感音画同步仍需要你用可听人声复测；不要把这当成“音画同步已验收”。

四、命令行参数（可选；GUI 双击不需要）
  LabBeamCapture.exe --fps 30|60|120
  LabBeamCapture.exe --region 100,100,1280,720   （物理像素 x,y,w,h）
  LabBeamCapture.exe --no-autostart
  LabBeamCapture.exe --no-audio                  （仅视频）
  LabBeamCapture.exe --record D:\videos\demo.flv  （GUI 预填本地输出路径）
  LabBeamCapture.exe --no-activate               （显示窗口但不抢前台焦点；验收用）
  # 无窗口 headless 验收（不弹窗、不抢焦点）：
  LabBeamCapture.exe --headless --record F:\tmp\test.flv --duration 10 --region 0,0,1000,700 --fps 30
  LabBeamCapture.exe --headless --rtmp labbeam_test --duration 12 --fps 30
    （--rtmp 接受房间号或完整 URL；与 --record 二选一；需要 MediaMTX 已在运行）
  --headless 成功条件：本地模式要求文件存在且写出视频包；RTMP 模式要求无错误且有视频包写出，
  不检查本地文件；退出码 0/1/2，详细字段见 capture.log。

五、限制与已知问题
  - 1C 只做 RTMP ingest/RTSP 回读/API 验证；HLS/WHEP/边车/信令/观看端/延迟测量属于阶段 2–4。
  - RTMP 没有自动重连、退避、重送 SPS/PPS/AAC 配置；推流中途 MediaMTX 重启/网络中断未做恢复测试。
  - 全屏 2560x1440 目标 30 fps 加编码后实测约 26.8–28.2 fps；区域 1000x700 约 30 fps；60 fps 目标
    约 53.9 fps；未达目标如实显示，不调数字。120 fps 编码路径未复测。
  - 视频 VFR：ffprobe 的 r_frame_rate/avg_frame_rate 是启发式估值，以包 PTS 为准；
    `ffmpeg -i file -f null -` 可能出现 null muxer 重复 DTS 提示，纯解码用 rawvideo/s16le 验证。
  - 音频固定 48 kHz/立体声/Int16，不做非 48k 设备重采样；麦克风/设备热插拔未处理。
  - 本机由代理启动的进程向 Videos/Downloads/Temp 写入返回 Permission denied；默认写应用数据目录，
    可点「浏览…」选其他可写目录；RTMP 模式不落盘。
  - 屏幕采集需要真实交互式桌面；锁屏、RDP 断开或没有桌面会话时无法抓屏。
  - 应用未做单实例限制；重复启动会各自抓屏并写同一日志。
  - 第三方组件：Qt 6.11.1（Widgets/Multimedia，LGPLv3，动态链接）；FFmpeg 7.1.1 完整共享构建
    （含 libx264、FFmpeg 原生 AAC、FLV/RTMP，GPL/LGPL 组件，动态链接，随包提供 DLL）；
    MediaMTX v1.23.0（MIT，集成媒体服务器，随包提供 exe/配置）；MinGW 运行时。
    自建：GDI 采集、最新帧槽、有界队列、PTS、AAC 采集/编码编排、音视频 DTS 交错、RTMP/本地输出编排、
    停机冲刷、Qt 现代界面/指标卡、脚本与文档。H.264/AAC 编码器和 FLV/RTMP 封装传输是 FFmpeg 的，
    MediaMTX 的协议实现也不是自研。

重要：如果双击后 1–2 秒内窗口消失，或日志停在“Preview started”附近：
  本机 1A 测试发现 GamePP（游戏加加）覆盖层会注入 GPP64.dll 并偶发导致本程序崩溃。
  请先退出 GamePP / 关闭它的游戏内覆盖层，再直接双击 LabBeamCapture.exe 或本启动脚本。
  如仍复现，把 capture.log（路径见界面右下角）和发生时间发给我。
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
