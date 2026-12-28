<#
.SYNOPSIS
    Downloads, SHA256-verifies, and extracts all project-local build tools and dependencies.
    Zero global PATH modifications. Zero admin privileges required.
#>
[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$CacheDir = Join-Path $Root ".cache\downloads"
$ToolsDir = Join-Path $Root "tools"
$DepsDir  = Join-Path $Root "deps"

New-Item -ItemType Directory -Force -Path $CacheDir, $ToolsDir, $DepsDir | Out-Null

function Get-FileWithLog([string]$Url, [string]$OutFile) {
    if (-not (Test-Path -LiteralPath $OutFile)) {
        Write-Host "Downloading $Url ..." -ForegroundColor Cyan
        & curl.exe -fSL --retry 3 -o $OutFile $Url
        if ($LASTEXITCODE -ne 0) { throw "Download failed: $Url" }
    } else {
        Write-Host "Using cached $OutFile" -ForegroundColor DarkGray
    }
    $hash = (Get-FileHash -LiteralPath $OutFile -Algorithm SHA256).Hash.ToLower()
    Write-Host "  SHA256: $hash" -ForegroundColor DarkCyan
    return $hash
}

function Assert-Sha256FromList([string]$ActualHash, [string]$HashFileUrl, [string]$ExpectedFileName) {
    $tmp = Join-Path $CacheDir ($ExpectedFileName + ".sha256.txt")
    & curl.exe -fSL --retry 3 -o $tmp $HashFileUrl
    if ($LASTEXITCODE -ne 0) { throw "Failed to download checksum file: $HashFileUrl" }
    $lines = Get-Content -LiteralPath $tmp
    $match = $lines | Where-Object { $_ -match [regex]::Escape($ExpectedFileName) } | Select-Object -First 1
    if (-not $match) { throw "Checksum entry for '$ExpectedFileName' not found in $HashFileUrl" }
    $expected = ($match -split '\s+')[0].Trim().ToLower()
    if ($ActualHash -ne $expected) {
        throw "SHA256 MISMATCH for ${ExpectedFileName}: got $ActualHash, expected $expected"
    }
    Write-Host "  VERIFIED against official checksum file." -ForegroundColor Green
}

$Results = @()

# 1. CMake 3.31.6 (portable win64 zip)
$cmakeZip = Join-Path $CacheDir "cmake-3.31.6-windows-x86_64.zip"
$cmakeUrl = "https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-windows-x86_64.zip"
$cmakeShaUrl = "https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-SHA-256.txt"
$h = Get-FileWithLog $cmakeUrl $cmakeZip
Assert-Sha256FromList $h $cmakeShaUrl "cmake-3.31.6-windows-x86_64.zip"
if (-not (Test-Path (Join-Path $ToolsDir "cmake\bin\cmake.exe"))) {
    $extractTmp = Join-Path $CacheDir "cmake_tmp"
    if (Test-Path $extractTmp) { Remove-Item $extractTmp -Recurse -Force }
    Expand-Archive -LiteralPath $cmakeZip -DestinationPath $extractTmp -Force
    New-Item -ItemType Directory -Force -Path (Join-Path $ToolsDir "cmake") | Out-Null
    Copy-Item (Join-Path $extractTmp "cmake-3.31.6-windows-x86_64\*") (Join-Path $ToolsDir "cmake") -Recurse -Force
    Remove-Item $extractTmp -Recurse -Force
}
$Results += [PSCustomObject]@{ Name="CMake"; Version="3.31.6"; SHA256=$h; Location="tools/cmake"; Url=$cmakeUrl }

# 2. Ninja 1.12.1 (portable win zip)
$ninjaZip = Join-Path $CacheDir "ninja-win-1.12.1.zip"
$ninjaUrl = "https://github.com/ninja-build/ninja/releases/download/v1.12.1/ninja-win.zip"
$h = Get-FileWithLog $ninjaUrl $ninjaZip
if (-not (Test-Path (Join-Path $ToolsDir "ninja\ninja.exe"))) {
    New-Item -ItemType Directory -Force -Path (Join-Path $ToolsDir "ninja") | Out-Null
    Expand-Archive -LiteralPath $ninjaZip -DestinationPath (Join-Path $ToolsDir "ninja") -Force
}
$Results += [PSCustomObject]@{ Name="Ninja"; Version="1.12.1"; SHA256=$h; Location="tools/ninja"; Url=$ninjaUrl }

# 3. PDFium (chromium/8230, non-V8 win-x64, BSD-3-Clause / Apache-2.0)
$pdfiumTgz = Join-Path $CacheDir "pdfium-win-x64-8230.tgz"
$pdfiumUrl = "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8230/pdfium-win-x64.tgz"
$h = Get-FileWithLog $pdfiumUrl $pdfiumTgz
if (-not (Test-Path (Join-Path $DepsDir "pdfium\include\fpdfview.h"))) {
    New-Item -ItemType Directory -Force -Path (Join-Path $DepsDir "pdfium") | Out-Null
    & tar.exe -xzf $pdfiumTgz -C (Join-Path $DepsDir "pdfium")
    if ($LASTEXITCODE -ne 0) { throw "Failed to extract PDFium" }
}
$Results += [PSCustomObject]@{ Name="PDFium"; Version="chromium/8230"; SHA256=$h; Location="deps/pdfium"; Url=$pdfiumUrl }

# 4. QPDF 11.10.1 (msvc64 zip, Apache-2.0)
$qpdfZip = Join-Path $CacheDir "qpdf-11.10.1-msvc64.zip"
$qpdfUrl = "https://github.com/qpdf/qpdf/releases/download/v11.10.1/qpdf-11.10.1-msvc64.zip"
$qpdfShaUrl = "https://github.com/qpdf/qpdf/releases/download/v11.10.1/qpdf-11.10.1.sha256"
$h = Get-FileWithLog $qpdfUrl $qpdfZip
Assert-Sha256FromList $h $qpdfShaUrl "qpdf-11.10.1-msvc64.zip"
if (-not (Test-Path (Join-Path $DepsDir "qpdf\include\qpdf\QPDF.hh"))) {
    $extractTmp = Join-Path $CacheDir "qpdf_tmp"
    if (Test-Path $extractTmp) { Remove-Item $extractTmp -Recurse -Force }
    Expand-Archive -LiteralPath $qpdfZip -DestinationPath $extractTmp -Force
    New-Item -ItemType Directory -Force -Path (Join-Path $DepsDir "qpdf") | Out-Null
    Copy-Item (Join-Path $extractTmp "qpdf-11.10.1-msvc64\*") (Join-Path $DepsDir "qpdf") -Recurse -Force
    Remove-Item $extractTmp -Recurse -Force
}
$Results += [PSCustomObject]@{ Name="QPDF"; Version="11.10.1"; SHA256=$h; Location="deps/qpdf"; Url=$qpdfUrl }

# 5. spdlog 1.15.0 (source archive, MIT)
$spdlogZip = Join-Path $CacheDir "spdlog-1.15.0.tar.gz"
$spdlogUrl = "https://github.com/gabime/spdlog/archive/refs/tags/v1.15.0.tar.gz"
$h = Get-FileWithLog $spdlogUrl $spdlogZip
if (-not (Test-Path (Join-Path $DepsDir "spdlog\CMakeLists.txt"))) {
    $extractTmp = Join-Path $CacheDir "spdlog_tmp"
    if (Test-Path $extractTmp) { Remove-Item $extractTmp -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $extractTmp, (Join-Path $DepsDir "spdlog") | Out-Null
    & tar.exe -xzf $spdlogZip -C $extractTmp --strip-components=1
    Copy-Item (Join-Path $extractTmp "*") (Join-Path $DepsDir "spdlog") -Recurse -Force
    Remove-Item $extractTmp -Recurse -Force
}
$Results += [PSCustomObject]@{ Name="spdlog"; Version="1.15.0"; SHA256=$h; Location="deps/spdlog"; Url=$spdlogUrl }

# 6. GoogleTest 1.15.2 (source archive, BSD-3-Clause, test-only)
$gtestZip = Join-Path $CacheDir "googletest-1.15.2.tar.gz"
$gtestUrl = "https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz"
$h = Get-FileWithLog $gtestUrl $gtestZip
if (-not (Test-Path (Join-Path $DepsDir "googletest\CMakeLists.txt"))) {
    $extractTmp = Join-Path $CacheDir "gtest_tmp"
    if (Test-Path $extractTmp) { Remove-Item $extractTmp -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $extractTmp, (Join-Path $DepsDir "googletest") | Out-Null
    & tar.exe -xzf $gtestZip -C $extractTmp --strip-components=1
    Copy-Item (Join-Path $extractTmp "*") (Join-Path $DepsDir "googletest") -Recurse -Force
    Remove-Item $extractTmp -Recurse -Force
}
$Results += [PSCustomObject]@{ Name="GoogleTest"; Version="1.15.2"; SHA256=$h; Location="deps/googletest"; Url=$gtestUrl }

Write-Host ""
Write-Host "=== FETCH SUMMARY ===" -ForegroundColor Green
$Results | Format-Table -AutoSize
$Results | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $CacheDir "deps_hashes.json") -Encoding UTF8
