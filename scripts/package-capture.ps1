<#
.SYNOPSIS
    Package the built LabBeamCapture.exe with Qt plugins and the MinGW runtime
    so it can be launched with a double-click on this machine.

.NOTES
    Build first with scripts/build-capture.ps1 (Release). The package is written
    to dist/LabBeamCapture-0.2.0-stage1b/ and zipped next to it.
    dist/ is intentionally git-ignored: it is a local deliverable, not source.
#>
[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt\6.11.1\mingw_64',
    [string]$MingwBin = 'C:\Qt\Tools\mingw1310_64\bin',
    [string]$FfmpegRoot = ''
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

# Locate the FFmpeg shared build whose runtime DLLs must sit beside the exe.
# This is required to avoid loading Qt's own avcodec-61.dll (no libx264).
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

$distRoot = Join-Path $repoRoot 'dist'
$packageName = 'LabBeamCapture-0.2.0-stage1b'
$packageDir = Join-Path $distRoot $packageName

# Safety: only ever delete the known package directory inside this repo's dist/.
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

# windeployqt copies Qt DLLs and plugins. MinGW's compiler runtime is not a Qt
# component, so copy it explicitly beside the exe.
foreach ($dllName in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    $source = Join-Path $MingwBin $dllName
    if (Test-Path -LiteralPath $source) {
        Copy-Item -LiteralPath $source -Destination (Join-Path $packageDir $dllName) -Force
    } else {
        Write-Warning "MinGW runtime DLL not found, package may fail to start: $source"
    }
}

# FFmpeg runtime used by the H.264/FLV pipeline. Copy it after windeployqt so
# our libx264-capable avcodec wins over any Qt FFmpeg DLL of the same name.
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

$runCommand = @'
@echo off
setlocal
cd /d "%~dp0"
start "" "LabBeamCapture.exe" %*
'@
Set-Content -LiteralPath (Join-Path $packageDir 'run-capture.cmd') -Value $runCommand -Encoding ascii
Set-Content -LiteralPath (Join-Path $packageDir '启动LabBeam.cmd') -Value $runCommand -Encoding ascii
Set-Content -LiteralPath (Join-Path $packageDir '启动采集预览.cmd') -Value $runCommand -Encoding ascii

$readme = @'
LabBeam 采集与本地录制（阶段 1B）— 独立运行包
================================================

启动：
  双击「启动LabBeam.cmd」（或 run-capture.cmd；兼容名称：启动采集预览.cmd）。
  启动后会自动抓取主屏并显示本地实时预览；点击「停止预览」可停止。

本地录制（阶段 1B 新增）：
  - 在「本地录制」一行确认或修改 FLV 输出路径。默认在
    C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\recordings\labbeam-<时间戳>.flv
  - 点击「开始录制 FLV」：如果预览未运行会先启动预览；按钮变为「停止录制」后再点一次，
    结束录制并写入 FLV 文件。停止预览/关闭窗口时也会先收尾录制。
  - 输出：H.264 Constrained Baseline / yuv420p / 1280x720 / 目标 2500 kbps；
    按真实采集时间写入 PTS（可变帧率）；画面保持比例，空白处填充黑边。
  - 录制状态显示「录制中 · 编码 N 帧 · 丢 N」；队列丢帧等详细统计写入日志。
  - 本阶段不含音频，也不含 RTMP/MediaMTX 推流（音频与 RTMP 在 1C，远端观看在后续阶段）。

常用操作：
  - 采集范围：默认主屏全屏。选择「选定区域」或点击「框选区域…」，拖动鼠标选择，按 Esc 取消。
  - 目标帧率：下拉 30 / 60 / 120 fps；停止状态下修改后点击「开始预览」生效；录制时不可修改。
  - 日志：界面右下角显示路径，通常为
    C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log

命令行参数（可选）：
  LabBeamCapture.exe --fps 30
  LabBeamCapture.exe --region 100,100,1280,720   （物理像素 x,y,w,h）
  LabBeamCapture.exe --no-autostart
  LabBeamCapture.exe --record D:\videos\demo.flv  （GUI 预填输出路径）
  LabBeamCapture.exe --headless --record F:\tmp\test.flv --duration 10 --fps 30 --region 0,0,1000,700
  --headless 不创建窗口，适合后台自动验收；必须给可写的输出路径。
  --no-activate 显示窗口但不抢前台焦点（验收用）。

本机已验证（Release，无窗口 headless；数据来自日志/ffprobe）：
  - 1000x700 区域 / 30 fps / 12 s：
      采集 29.98 fps，编码 361 帧，写出 361 包，丢帧 0；FLV 2,900,815 字节，时长 12.025 s，
      H.264 Constrained Baseline / 1280x720 / yuv420p，ffprobe PTS 单调，纯解码校验通过。
  - 2560x1440 全屏 / 30 fps / 10 s：
      采集 26.77 fps（未达 30），编码 270 帧，写出 270 包，丢帧 0；FLV 2,711,369 字节，时长 10.043 s。
  - 640x480 区域 / 60 fps / 6 s：
      采集 53.89 fps（未达 60），编码 329 帧，写出 329 包，丢帧 0；FLV 538,146 字节，时长 6.086 s。
  - 单元测试：BoundedQueue 满队列淘汰最旧帧、close 后耗尽、阻塞消费者唤醒；FrameTimeline
    首帧 0、真实间隔保留、重复/回退时间戳钳制。CTest 1/1 通过。

说明与限制：
  - 本阶段（1B）只做采集 + 预览 + H.264 + 本地 FLV；音频、RTMP、MediaMTX、远端观看尚未实现。
  - 帧率是真实值而非承诺：全屏 30 fps 在启用编码后约 26.8 fps；1000x700 区域可达约 30 fps。
  - 视频为可变帧率（VFR）：ffprobe 的 r_frame_rate/avg_frame_rate 是启发式估值（如 60/1 或 1000/33），
    以包时间戳为准；视频 PTS/DTS 单调不减，首帧 PTS=0。`ffmpeg -i file -f null -` 对 VFR 输入
    偶尔会打印 null muxer 的重复 DTS 提示；纯解码请用
    `ffmpeg -v error -i file -map 0:v:0 -f rawvideo -pix_fmt yuv420p -y NUL`（已验证 exit 0）。
  - 默认输出放在应用数据目录：本机测试环境里，代理启动的进程向 Videos/Downloads/Temp 写文件
    会得到 Permission denied；应用数据目录和项目目录可写。可用「浏览…」选择其他可写目录。
  - 正在录制时停止预览/关闭窗口，会先停采集送入、冲刷编码器、写 FLV trailer，再结束进程（尽力而为）。
  - 屏幕采集需要真实交互式桌面；锁屏、RDP 断开或没有桌面会话时无法抓屏。
  - 第三方组件：Qt 6.11.1（LGPLv3，动态链接）；FFmpeg 7.1.1 完整共享构建（含 libx264，GPL/LGPL
    组件，动态链接，随包提供 DLL）；MinGW 运行时。自建：GDI 采集、最新帧槽、有界队列、PTS 时间轴、
    H.264/FLV 管线编排、Qt UI、脚本与文档。MediaMTX 等后续组件尚未接入。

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
