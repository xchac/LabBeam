<#
.概要
    启动/停止 LabBeam 阶段 2 使用的本机 MediaMTX v1.23.0 实例。

.说明
    仅用于本地演示：RTMP ingest（:1935）、RTSP（:8554）、HLS（:8888）、
    WebRTC（:8889）与 API（:9997），使用 deploy/mediamtx/mediamtx.yml。
    MediaMTX 是集成的第三方组件，不属于 LabBeam 自研代码。
    -Record 会用临时配置打开 MediaMTX 内置录制（默认关闭），录制文件写入
    .tools/recordings/<path>/，该目录被 git 忽略。

.示例
    pwsh -File scripts/run-mediamtx.ps1
    pwsh -File scripts/run-mediamtx.ps1 -Record
    pwsh -File scripts/run-mediamtx.ps1 -Stop
#>
[CmdletBinding()]
param(
    [switch]$Stop,
    [switch]$Record,
    [string]$MediaMtxExe = '',
    [string]$Config = '',
    [int]$WaitSeconds = 3
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$toolsRoot = Join-Path $repoRoot '.tools'
$runDir = Join-Path $toolsRoot 'run'
$logDir = Join-Path $toolsRoot 'logs'
$pidFile = Join-Path $runDir 'mediamtx.pid'
$recordConfigPath = Join-Path $runDir 'mediamtx-record.yml'
$outLog = Join-Path $logDir 'mediamtx.out.log'
$errLog = Join-Path $logDir 'mediamtx.err.log'

if (-not $Config) {
    $Config = Join-Path $repoRoot 'deploy\mediamtx\mediamtx.yml'
}

function Get-RunningProcess {
    if (-not (Test-Path -LiteralPath $pidFile)) {
        return $null
    }
    $savedPid = (Get-Content -LiteralPath $pidFile -ErrorAction SilentlyContinue | Select-Object -First 1).Trim()
    if (-not $savedPid) {
        return $null
    }
    $proc = Get-Process -Id ([int]$savedPid) -ErrorAction SilentlyContinue
    if ($proc -and $proc.ProcessName -match 'mediamtx') {
        return $proc
    }
    return $null
}

if ($Stop) {
    $proc = Get-RunningProcess
    if (-not $proc) {
        Remove-Item -LiteralPath $pidFile -Force -ErrorAction SilentlyContinue
        Write-Host 'MediaMTX is not running (no valid PID file).'
        exit 0
    }
    Stop-Process -Id $proc.Id -Force
    Remove-Item -LiteralPath $pidFile, $recordConfigPath -Force -ErrorAction SilentlyContinue
    Write-Host "Stopped MediaMTX (pid $($proc.Id))."
    exit 0
}

$running = Get-RunningProcess
if ($running) {
    Write-Host "MediaMTX already running (pid $($running.Id))."
    Write-Host '  API:  http://127.0.0.1:9997/v3/paths/list'
    Write-Host '  RTMP: rtmp://127.0.0.1:1935/room_<id>'
    if ($Record) {
        Write-Warning '-Record 需要重启 MediaMTX 才生效；请先执行 -Stop 再带 -Record 启动。'
        exit 1
    }
    exit 0
}

if (-not $MediaMtxExe) {
    $candidate = Join-Path $toolsRoot 'mediamtx-v1.23.0\mediamtx.exe'
    if (Test-Path -LiteralPath $candidate) {
        $MediaMtxExe = $candidate
    } else {
        $cmd = Get-Command mediamtx -ErrorAction SilentlyContinue
        if ($cmd) {
            $MediaMtxExe = $cmd.Source
        }
    }
}
if (-not $MediaMtxExe -or -not (Test-Path -LiteralPath $MediaMtxExe)) {
    throw "mediamtx.exe not found. Install MediaMTX v1.23.0 to .tools\mediamtx-v1.23.0 or pass -MediaMtxExe."
}
if (-not (Test-Path -LiteralPath $Config)) {
    throw "MediaMTX config not found: $Config"
}

New-Item -ItemType Directory -Path $runDir -Force | Out-Null
New-Item -ItemType Directory -Path $logDir -Force | Out-Null
Remove-Item -LiteralPath $outLog, $errLog -Force -ErrorAction SilentlyContinue

# -Record：不改仓库里的默认配置，而是基于它生成临时配置（record: no -> yes）。
$effectiveConfig = $Config
if ($Record) {
    $raw = Get-Content -LiteralPath $Config -Raw
    $patched = $raw -replace '(?m)^(\s*record:\s*)no\s*$', '${1}yes'
    if ($patched -eq $raw) {
        throw "无法在配置中找到 'record: no'，不能启用录制：$Config"
    }
    Set-Content -LiteralPath $recordConfigPath -Value $patched -Encoding utf8
    $effectiveConfig = $recordConfigPath
    Write-Host "Recording enabled via temporary config: $recordConfigPath"
    Write-Host '  Recordings: .tools/recordings/<path>/ (MediaMTX built-in recorder)'
} else {
    Remove-Item -LiteralPath $recordConfigPath -Force -ErrorAction SilentlyContinue
}

$proc = Start-Process -FilePath $MediaMtxExe -ArgumentList @($effectiveConfig) -WorkingDirectory $repoRoot `
    -RedirectStandardOutput $outLog -RedirectStandardError $errLog -PassThru -WindowStyle Hidden
Set-Content -LiteralPath $pidFile -Value $proc.Id -Encoding ascii
Start-Sleep -Seconds $WaitSeconds
$proc.Refresh()
if ($proc.HasExited) {
    Remove-Item -LiteralPath $pidFile -Force -ErrorAction SilentlyContinue
    Write-Host "MediaMTX exited early with code $($proc.ExitCode). Log:"
    Get-Content -LiteralPath $outLog, $errLog -ErrorAction SilentlyContinue | Select-Object -Last 20
    exit 1
}

Write-Host "Started MediaMTX v1.23.0 (pid $($proc.Id))."
Write-Host '  API:  http://127.0.0.1:9997/v3/paths/list'
Write-Host '  RTMP: rtmp://127.0.0.1:1935/room_<id>'
Write-Host '  RTSP: rtsp://127.0.0.1:8554/room_<id>'
Write-Host '  HLS:  http://127.0.0.1:8888/room_<id>/index.m3u8'
Write-Host "  Logs: $outLog"
Write-Host '  Stop: pwsh -File scripts/run-mediamtx.ps1 -Stop'
