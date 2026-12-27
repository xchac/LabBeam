#requires -Version 5.1
<#
.SYNOPSIS
  启动 LabBeam 静态观看页的本地开发 / 验收服务。

.DESCRIPTION
  调用 web-viewer/dev-server.mjs（仅使用 Node 内置模块，无第三方依赖）托管 web-viewer/。
  默认监听 127.0.0.1:8081，避免与阶段 3 信令服务的 :8080 冲突。
  仅用于本地开发与验收；阶段 3 由 signaling 服务托管同一套静态文件。
  本脚本会阻塞终端直到按 Ctrl+C 停止（静态服务随 Node 进程退出）。

.PARAMETER Port
  监听端口，默认 8081。

.PARAMETER BindAddress
  监听地址，默认 127.0.0.1（仅本机可访问）。需要局域网访问时可设为 0.0.0.0。

.PARAMETER Room
  可选：仅用于在启动信息里打印带房间号的示例 URL，不改变服务行为。

.EXAMPLE
  pwsh -File scripts/serve-web-viewer.ps1
  # 浏览器打开：http://127.0.0.1:8081/?room=s2viewer

.EXAMPLE
  pwsh -File scripts/serve-web-viewer.ps1 -Port 8081 -Room s2viewer

.NOTES
  验收自动化可用 Start-Process 后台启动本脚本（或直接 node web-viewer/dev-server.mjs），
  测试结束后仅停止自己启动的进程 PID。
#>
[CmdletBinding()]
param(
  [ValidateRange(1, 65535)]
  [int]$Port = 8081,

  [string]$BindAddress = '127.0.0.1',

  [string]$Room = ''
)

$ErrorActionPreference = 'Stop'

# 重定向日志时也让中文提示按 UTF-8 输出（终端交互不受影响；Node 子进程本身输出 UTF-8）
try {
  [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
  $OutputEncoding = [System.Text.Encoding]::UTF8
} catch { /* 忽略：某些宿主不支持设置控制台编码 */ }

$repoRoot = Split-Path -Parent $PSScriptRoot
$serverPath = Join-Path $repoRoot 'web-viewer\dev-server.mjs'
if (-not (Test-Path -LiteralPath $serverPath)) {
  throw "未找到静态服务脚本：$serverPath"
}

$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) {
  throw '未找到 node。请安装 Node.js，或使用任意静态文件服务器托管 web-viewer/ 目录（页面本身不需要 Node 运行时）。'
}

$pageBase = "http://${BindAddress}:${Port}/"
Write-Host "LabBeam 观看页本地静态服务（仅开发 / 验收用）"
Write-Host "  页面：$pageBase"
if ($Room) {
  Write-Host "  示例：${pageBase}?room=$Room&host=127.0.0.1"
} else {
  Write-Host "  示例：${pageBase}?room=s2viewer&host=127.0.0.1"
}
Write-Host '按 Ctrl+C 停止。'

& $node.Source $serverPath --port $Port --bind $BindAddress
exit $LASTEXITCODE
