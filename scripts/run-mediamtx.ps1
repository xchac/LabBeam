<#
.SYNOPSIS
    Start/stop the local MediaMTX v1.23.0 instance used by LabBeam stage 1C.

.DESCRIPTION
    Local demo only: RTMP ingest (:1935), RTSP (:8554), HLS (:8888), WebRTC
    (:8889) and API (:9997). Uses deploy/mediamtx/mediamtx.yml.
    MediaMTX is an integrated third-party component, not part of LabBeam code.

.EXAMPLE
    pwsh -File scripts/run-mediamtx.ps1
    pwsh -File scripts/run-mediamtx.ps1 -Stop
#>
[CmdletBinding()]
param(
    [switch]$Stop,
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
    Remove-Item -LiteralPath $pidFile -Force -ErrorAction SilentlyContinue
    Write-Host "Stopped MediaMTX (pid $($proc.Id))."
    exit 0
}

$running = Get-RunningProcess
if ($running) {
    Write-Host "MediaMTX already running (pid $($running.Id))."
    Write-Host '  API:  http://127.0.0.1:9997/v3/paths/list'
    Write-Host '  RTMP: rtmp://127.0.0.1:1935/room_<id>'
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

$proc = Start-Process -FilePath $MediaMtxExe -ArgumentList @($Config) -WorkingDirectory $repoRoot `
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
