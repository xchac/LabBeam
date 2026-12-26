<#
.SYNOPSIS
    Build the LabBeam capture client (stage 1A preview) with the local Qt 6.11.1
    MinGW kit. Qt Creator can build the same CMake project through its kit; this
    script is for repeatable command-line builds and packaging.

.EXAMPLE
    pwsh -File scripts/build-capture.ps1
    pwsh -File scripts/build-capture.ps1 -Clean
#>
[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$BuildType = 'Release',

    [string]$QtRoot = 'C:\Qt\6.11.1\mingw_64',
    [string]$MingwBin = 'C:\Qt\Tools\mingw1310_64\bin',
    [string]$NinjaDir = 'C:\Qt\Tools\Ninja',
    [string]$CMakeExe = 'C:\Qt\Tools\CMake_64\bin\cmake.exe',
    [string]$FfmpegRoot = '',

    [switch]$Clean,
    [switch]$Test
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $repoRoot 'capture-client'
$buildDir = Join-Path $sourceDir 'build'

function Require-Path([string]$Path, [string]$Label) {
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "$Label not found: $Path. Install the Qt 6.11.1 MinGW kit or pass the right path parameter."
    }
}

Require-Path $QtRoot 'Qt root'
Require-Path $MingwBin 'MinGW bin directory'
Require-Path $NinjaDir 'Ninja directory'
if (-not (Test-Path -LiteralPath $CMakeExe)) {
    $cmakeOnPath = Get-Command cmake -ErrorAction SilentlyContinue
    if (-not $cmakeOnPath) {
        throw "CMake not found: $CMakeExe"
    }
    $CMakeExe = $cmakeOnPath.Source
}

if ($Clean -and (Test-Path -LiteralPath $buildDir)) {
    $resolvedBuild = [System.IO.Path]::GetFullPath($buildDir)
    $resolvedSource = [System.IO.Path]::GetFullPath($sourceDir)
    if (-not $resolvedBuild.StartsWith($resolvedSource + [System.IO.Path]::DirectorySeparatorChar, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to clean an unexpected path: $resolvedBuild"
    }
    Remove-Item -LiteralPath $buildDir -Recurse -Force
}

# Locate the FFmpeg shared development build (include/lib/bin).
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
if (-not $FfmpegRoot -or -not (Test-Path -LiteralPath (Join-Path $FfmpegRoot 'include\libavcodec\avcodec.h'))) {
    throw "FFmpeg development files not found. Pass -FfmpegRoot <root with include/lib/bin> or set FFMPEG_ROOT."
}

$qtForCmake = $QtRoot -replace '\\', '/'
$mingwForCmake = $MingwBin -replace '\\', '/'
$ninjaForCmake = (Join-Path $NinjaDir 'ninja.exe') -replace '\\', '/'
$ffmpegForCmake = $FfmpegRoot -replace '\\', '/'

$env:PATH = "$MingwBin;$QtRoot\bin;$NinjaDir;" + $env:PATH

Write-Host "FFmpeg root: $FfmpegRoot"
Write-Host "Configuring LabBeamCapture ($BuildType)..."
& $CMakeExe -S $sourceDir -B $buildDir -G Ninja `
    "-DCMAKE_BUILD_TYPE=$BuildType" `
    "-DCMAKE_PREFIX_PATH=$qtForCmake" `
    "-DCMAKE_CXX_COMPILER=$mingwForCmake/g++.exe" `
    "-DCMAKE_MAKE_PROGRAM=$ninjaForCmake" `
    "-DFFMPEG_ROOT=$ffmpegForCmake"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

Write-Host "Building LabBeamCapture..."
& $CMakeExe --build $buildDir --parallel
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

$exePath = Join-Path $buildDir 'LabBeamCapture.exe'
if (-not (Test-Path -LiteralPath $exePath)) {
    throw "Build finished but executable was not found: $exePath"
}
Write-Host "Built: $exePath"

if ($Test) {
    $ctest = Join-Path (Split-Path $CMakeExe -Parent) 'ctest.exe'
    if (-not (Test-Path -LiteralPath $ctest)) {
        $ctest = (Get-Command ctest -ErrorAction SilentlyContinue).Source
    }
    if (-not $ctest) {
        throw 'ctest not found; cannot run tests.'
    }
    Write-Host 'Running CTest...'
    & $ctest --test-dir $buildDir --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}
