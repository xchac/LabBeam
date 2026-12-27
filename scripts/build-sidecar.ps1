<#
.概要
    构建 LabBeam 阶段 2 转码边车（transcoder-sidecar，Go 标准库，Windows amd64）。
    默认只构建；加 -Test 会先运行 go vet 与 go test，再构建 exe。

    运行配置全部来自环境变量（见 transcoder-sidecar/README.md），构建不需要网络：
    模块只依赖 Go 标准库，没有第三方 go.mod 依赖。

.示例
    pwsh -File scripts/build-sidecar.ps1
    pwsh -File scripts/build-sidecar.ps1 -Test
    pwsh -File scripts/build-sidecar.ps1 -Test -Output transcoder-sidecar\bin\labbeam-sidecar.exe

.说明
    默认输出：<仓库根>\.tools\sidecar-dev\bin\labbeam-sidecar.exe（本地产物目录，已被 .gitignore 忽略）。
    Go 默认缓存/临时目录在本机受控环境中不可写时，脚本会回退到
    <仓库根>\.tools\sidecar-dev\{go-cache,go-path,tmp}；可用 GOCACHE/GOPATH/GOTMPDIR 环境变量覆盖。
#>
[CmdletBinding()]
param(
    # 输出 exe 路径；相对路径以仓库根为基准。默认 .tools\sidecar-dev\bin\labbeam-sidecar.exe。
    [string]$Output = '',

    # 注入 main.version（labbeam-sidecar -version 显示）。
    [string]$Version = '0.1.0-stage2',

    # 指定 go.exe；默认依次使用 GO_BIN、.tools\go\bin\go.exe、PATH 上的 go。
    [string]$GoExe = '',

    # 构建前运行 go vet 与 go test ./...（任一失败则中止，不产出 exe）。
    [switch]$Test
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$moduleDir = Join-Path $repoRoot 'transcoder-sidecar'
$devDir = Join-Path $repoRoot '.tools\sidecar-dev'

if (-not (Test-Path -LiteralPath (Join-Path $moduleDir 'go.mod'))) {
    throw "找不到 Go 模块目录：$moduleDir"
}

# 解析输出路径（默认放在本地产物目录，避免未提交的二进制出现在源码目录）。
if (-not $Output) {
    $Output = Join-Path $devDir 'bin\labbeam-sidecar.exe'
} elseif (-not [System.IO.Path]::IsPathRooted($Output)) {
    $Output = Join-Path $repoRoot $Output
}
$Output = [System.IO.Path]::GetFullPath($Output)

# 定位 Go 工具链。
if (-not $GoExe) {
    if ($env:GO_BIN) {
        $GoExe = $env:GO_BIN
    } else {
        $bundled = Join-Path $repoRoot '.tools\go\bin\go.exe'
        if (Test-Path -LiteralPath $bundled) {
            $GoExe = $bundled
        } else {
            $goCommand = Get-Command go -ErrorAction SilentlyContinue
            if (-not $goCommand) {
                throw '找不到 Go 工具链：请安装 Go，或把 go.exe 放到 .tools\go\bin，或通过 -GoExe / GO_BIN 指定。'
            }
            $GoExe = $goCommand.Source
        }
    }
}
if (-not (Test-Path -LiteralPath $GoExe)) {
    throw "找不到 go.exe：$GoExe"
}

# Go 构建缓存/模块缓存/临时目录：未显式设置时落到仓库内的本地目录，保证受控环境也能构建。
if (-not $env:GOCACHE) { $env:GOCACHE = Join-Path $devDir 'go-cache' }
if (-not $env:GOPATH) { $env:GOPATH = Join-Path $devDir 'go-path' }
if (-not $env:GOTMPDIR) { $env:GOTMPDIR = Join-Path $devDir 'tmp' }

$outputDir = Split-Path -Parent $Output
foreach ($dir in @($env:GOCACHE, $env:GOPATH, $env:GOTMPDIR, $outputDir)) {
    if ($dir -and -not (Test-Path -LiteralPath $dir)) {
        New-Item -ItemType Directory -Force -Path $dir | Out-Null
    }
}

# 固定为 Windows amd64 静态构建；不启用 CGO（不依赖 MinGW/gcc）。
$env:CGO_ENABLED = '0'
$env:GOOS = 'windows'
$env:GOARCH = 'amd64'

Push-Location $moduleDir
try {
    Write-Host ('Go: ' + (& $GoExe version))
    if ($LASTEXITCODE -ne 0) {
        throw "无法运行 go version（exit $LASTEXITCODE）：$GoExe"
    }

    if ($Test) {
        Write-Host '运行 go vet ./... ...'
        & $GoExe vet ./...
        if ($LASTEXITCODE -ne 0) {
            throw "go vet 失败（exit $LASTEXITCODE）"
        }
        Write-Host '运行 go test -count=1 ./... ...'
        & $GoExe test -count=1 ./...
        if ($LASTEXITCODE -ne 0) {
            throw "go test 失败（exit $LASTEXITCODE）"
        }
    }

    $ldflags = "-s -w -X main.version=$Version"
    Write-Host "构建 labbeam-sidecar ($Version, windows/amd64) -> $Output"
    & $GoExe build -trimpath "-ldflags=$ldflags" -o $Output .
    if ($LASTEXITCODE -ne 0) {
        throw "go build 失败（exit $LASTEXITCODE）"
    }
} finally {
    Pop-Location
}

if (-not (Test-Path -LiteralPath $Output)) {
    throw "构建结束但未找到输出文件：$Output"
}
$built = Get-Item -LiteralPath $Output
$sha256 = (Get-FileHash -LiteralPath $Output -Algorithm SHA256).Hash
Write-Host "Built: $($built.FullName)"
Write-Host ("Size: {0:N0} bytes" -f $built.Length)
Write-Host "SHA256: $sha256"
Write-Host "Version: $Version"
