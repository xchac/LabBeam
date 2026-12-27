<#
.概要
    关闭“游戏加加”（GamePP）的覆盖层相关进程，避免其向 LabBeamCapture 注入
    GPP64.dll 而导致启动数秒后 APPCRASH。

.说明
    只结束当前运行中的 GamePP.exe / GPPPlatform.exe，不卸载、不修改游戏加加配置。
    本机存在登录时自动启动游戏加加的计划任务 GamePlusPlus；若不禁用它，
    重启登录后游戏加加会再次运行。禁用它需要管理员权限：
        Disable-ScheduledTask -TaskName GamePlusPlus
    或在“任务计划程序”中禁用 GamePlusPlus，或在游戏加加设置中关闭开机自启/游戏内覆盖。
    运行前请先保存工作；游戏加加覆盖层会把游戏内提示一并关闭。

.示例
    pwsh -File scripts/stop-gamepp-overlay.ps1
    pwsh -File scripts/stop-gamepp-overlay.ps1 -Quiet
#>
[CmdletBinding()]
param(
    [switch]$Quiet
)

$ErrorActionPreference = 'Stop'
$names = @('GamePP', 'GPPPlatform')

$running = @(Get-Process -Name $names -ErrorAction SilentlyContinue)
if ($running.Count -eq 0) {
    if (-not $Quiet) {
        Write-Host '游戏加加覆盖层（GamePP/GPPPlatform）未在运行，LabBeamCapture 应可正常启动。'
    }
    exit 0
}

if (-not $Quiet) {
    Write-Host "检测到游戏加加覆盖层进程：$($running | ForEach-Object { $_.ProcessName } | Sort-Object -Unique -join ', ')"
    Write-Host '正在关闭……'
}

foreach ($process in $running) {
    Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
}
Start-Sleep -Milliseconds 900

$remaining = @(Get-Process -Name $names -ErrorAction SilentlyContinue)
if ($remaining.Count -gt 0) {
    foreach ($process in $remaining) {
        Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Milliseconds 700
    $remaining = @(Get-Process -Name $names -ErrorAction SilentlyContinue)
}

if ($remaining.Count -gt 0) {
    Write-Error "仍有游戏加加进程未能关闭：$($remaining | ForEach-Object { "$($_.ProcessName)($($_.Id))" } | Out-String)。请在任务管理器中手动结束，或重启后再试。"
    exit 1
}

if (-not $Quiet) {
    Write-Host '已关闭游戏加加覆盖层。现在可以重新运行 LabBeamCapture（Qt Creator 里点运行，或启动包内 exe）。'
    $task = Get-ScheduledTask -TaskName 'GamePlusPlus' -ErrorAction SilentlyContinue
    if ($task) {
        Write-Host "提示：登录自启任务 GamePlusPlus 当前状态为 $($task.State)；下次登录若它重新启动游戏加加，请先再次运行本脚本，或以管理员身份禁用它："
        Write-Host '  Disable-ScheduledTask -TaskName GamePlusPlus'
    }
}
exit 0
