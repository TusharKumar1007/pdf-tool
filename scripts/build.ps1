<#
.SYNOPSIS
    Reproducible build script using project-local CMake/Ninja and MSVC vcvars64.bat.
    Never modifies global PATH.
#>
[CmdletBinding()]
param(
    [ValidateSet("release", "debug")]
    [string]$Config = "release",
    [switch]$RunTests
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$CMakeExe = Join-Path $Root "tools\cmake\bin\cmake.exe"
$NinjaDir = Join-Path $Root "tools\ninja"
$CTestExe = Join-Path $Root "tools\cmake\bin\ctest.exe"

if (-not (Test-Path $CMakeExe)) { throw "Missing project-local CMake at $CMakeExe" }
if (-not (Test-Path (Join-Path $NinjaDir "ninja.exe"))) { throw "Missing project-local Ninja in $NinjaDir" }

# Locate vswhere to load MSVC vcvars64.bat cleanly inside this process only
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found. Ensure VS 2022 Build Tools is installed." }

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    $fallback = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools"
    if (Test-Path (Join-Path $fallback "VC\Auxiliary\Build\vcvars64.bat")) {
        $vsPath = $fallback
    }
}
if (-not $vsPath) { throw "VS 2022 C++ Build Tools (MSVC v143) not found." }

$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }

$preset = if ($Config -eq "release") { "windows-msvc-release" } else { "windows-msvc-debug" }
$buildDir = Join-Path $Root "build\$Config"

$cacheDir = Join-Path $Root ".cache"
New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
$tmpCmd = Join-Path $cacheDir "run_build_$Config.cmd"

$lines = @(
    "@echo off",
    "call `"$vcvars`" >nul",
    "if errorlevel 1 exit /b %errorlevel%",
    "set `"PATH=$NinjaDir;%PATH%`"",
    "`"$CMakeExe`" --preset $preset",
    "if errorlevel 1 exit /b %errorlevel%",
    "`"$CMakeExe`" --build --preset $Config",
    "if errorlevel 1 exit /b %errorlevel%"
)
if ($RunTests) {
    $lines += "`"$CTestExe`" --test-dir `"$buildDir`" --output-on-failure"
    $lines += "if errorlevel 1 exit /b %errorlevel%"
}
$lines | Set-Content -LiteralPath $tmpCmd -Encoding ASCII

& cmd.exe /c $tmpCmd
$exitCode = $LASTEXITCODE
Remove-Item -LiteralPath $tmpCmd -ErrorAction SilentlyContinue
if ($exitCode -ne 0) {
    throw "Build failed with exit code $exitCode"
}
Write-Host "Build ($Config) succeeded!" -ForegroundColor Green
