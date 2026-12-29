<#
.SYNOPSIS
    Builds 32-bit (x86) PDF Studio using project-local CMake/Ninja, Qt 5.15.2 x86,
    PDFium win-x86, QPDF msvc32, and MSVC vcvars32.bat.
    Never modifies global PATH.
#>
[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$CMakeExe = Join-Path $Root "tools\cmake\bin\cmake.exe"
$NinjaDir = Join-Path $Root "tools\ninja"

if (-not (Test-Path $CMakeExe)) { throw "Missing project-local CMake at $CMakeExe" }
if (-not (Test-Path (Join-Path $NinjaDir "ninja.exe"))) { throw "Missing project-local Ninja in $NinjaDir" }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = if (Test-Path $vswhere) {
    & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
} else { $null }
if (-not $vsPath) {
    $fallback = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools"
    if (Test-Path (Join-Path $fallback "VC\Auxiliary\Build\vcvars32.bat")) {
        $vsPath = $fallback
    }
}
if (-not $vsPath) { throw "VS 2022 C++ Build Tools (MSVC v143 x86) not found." }

$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvarsall.bat"
if (-not (Test-Path $vcvars)) { throw "vcvarsall.bat not found at $vcvars" }

$cacheDir = Join-Path $Root ".cache"
New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
$tmpCmd = Join-Path $cacheDir "run_build_x86.cmd"

$lines = @(
    "@echo off",
    "call `"$vcvars`" amd64_x86 >nul",
    "if errorlevel 1 exit /b %errorlevel%",
    "set `"PATH=$NinjaDir;%PATH%`"",
    "`"$CMakeExe`" --preset windows-x86-release",
    "if errorlevel 1 exit /b %errorlevel%",
    "`"$CMakeExe`" --build --preset x86-release",
    "if errorlevel 1 exit /b %errorlevel%"
)
$lines | Set-Content -LiteralPath $tmpCmd -Encoding ASCII

& cmd.exe /c $tmpCmd
$exitCode = $LASTEXITCODE
Remove-Item -LiteralPath $tmpCmd -ErrorAction SilentlyContinue
if ($exitCode -ne 0) {
    throw "x86 build failed with exit code $exitCode"
}
Write-Host "Build (x86-release) succeeded!" -ForegroundColor Green
