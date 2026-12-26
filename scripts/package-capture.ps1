<#
.SYNOPSIS
    Package the built LabBeamCapture.exe with Qt plugins and the MinGW runtime
    so it can be launched with a double-click on this machine.

.NOTES
    Build first with scripts/build-capture.ps1 (Release). The package is written
    to dist/LabBeamCapture-0.1.0-stage1a/ and zipped next to it.
    dist/ is intentionally git-ignored: it is a local deliverable, not source.
#>
[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt\6.11.1\mingw_64',
    [string]$MingwBin = 'C:\Qt\Tools\mingw1310_64\bin'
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

$distRoot = Join-Path $repoRoot 'dist'
$packageName = 'LabBeamCapture-0.1.0-stage1a'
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

$runCommand = @'
@echo off
setlocal
cd /d "%~dp0"
start "" "LabBeamCapture.exe" %*
'@
Set-Content -LiteralPath (Join-Path $packageDir 'run-capture.cmd') -Value $runCommand -Encoding ascii
Set-Content -LiteralPath (Join-Path $packageDir '启动采集预览.cmd') -Value $runCommand -Encoding ascii

$readme = @'
LabBeam 采集预览（阶段 1A）— 独立运行包
======================================

启动：
  双击「启动采集预览.cmd」（或 run-capture.cmd）。
  启动后会自动开始抓取主屏并显示本地实时预览；点击「停止预览」可停止。

常用操作：
  - 采集范围：默认主屏全屏。选择「选定区域」或点击「框选区域…」，在屏幕上拖动鼠标选择区域，按 Esc 取消。
  - 目标帧率：下拉选择 30 / 60 / 120 fps，停止状态下修改后点击「开始预览」生效。
  - 日志：界面右下角显示路径，通常为
    C:\Users\<用户名>\AppData\LocalLow\LabBeam\LabBeamCapture\capture.log

命令行参数（可选）：
  LabBeamCapture.exe --fps 30
  LabBeamCapture.exe --region 100,100,1280,720   （物理像素 x,y,w,h）
  LabBeamCapture.exe --no-autostart

说明：
  - 本阶段（1A）只做采集与本地预览；H.264/AAC 编码、FLV/RTMP 推流在后续阶段接入。
  - 屏幕采集需要真实交互式桌面；锁屏、RDP 断开或没有桌面会话时无法抓屏。
  - 第三方组件：Qt 6.11.1（LGPLv3，动态链接，随包提供 DLL）；本阶段未使用 FFmpeg。

重要：如果双击后 1–2 秒内窗口消失，或日志停在“Preview started”附近：
  本机测试发现 GamePP（游戏加加）覆盖层会注入 GPP64.dll 并偶发导致本程序崩溃。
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
