<#
.SYNOPSIS
    Downloads, SHA256-verifies, and extracts isolated 32-bit (x86) dependencies
    under deps/x86/ without touching 64-bit deps/ or global PATH.
#>
[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root     = Split-Path -Parent $PSScriptRoot
$CacheDir = Join-Path $Root ".cache\downloads_x86"
$DepsX86  = Join-Path $Root "deps\x86"
$AqtVenv  = Join-Path $Root ".cache\aqt_venv"

New-Item -ItemType Directory -Force -Path $CacheDir, $DepsX86 | Out-Null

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

# 1. PDFium (chromium/8230, non-V8 win-x86, BSD-3-Clause / Apache-2.0)
$pdfiumTgz = Join-Path $CacheDir "pdfium-win-x86-8230.tgz"
$pdfiumUrl = "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8230/pdfium-win-x86.tgz"
$hPdf = Get-FileWithLog $pdfiumUrl $pdfiumTgz
if (-not (Test-Path (Join-Path $DepsX86 "pdfium\include\fpdfview.h"))) {
    New-Item -ItemType Directory -Force -Path (Join-Path $DepsX86 "pdfium") | Out-Null
    & tar.exe -xzf $pdfiumTgz -C (Join-Path $DepsX86 "pdfium")
    if ($LASTEXITCODE -ne 0) { throw "Failed to extract PDFium x86" }
}

# 2. QPDF 11.10.1 (msvc32 zip, Apache-2.0)
$qpdfZip = Join-Path $CacheDir "qpdf-11.10.1-msvc32.zip"
$qpdfUrl = "https://github.com/qpdf/qpdf/releases/download/v11.10.1/qpdf-11.10.1-msvc32.zip"
$qpdfShaUrl = "https://github.com/qpdf/qpdf/releases/download/v11.10.1/qpdf-11.10.1.sha256"
$hQpdf = Get-FileWithLog $qpdfUrl $qpdfZip
Assert-Sha256FromList $hQpdf $qpdfShaUrl "qpdf-11.10.1-msvc32.zip"
if (-not (Test-Path (Join-Path $DepsX86 "qpdf\include\qpdf\QPDF.hh"))) {
    $extractTmp = Join-Path $CacheDir "qpdf_x86_tmp"
    if (Test-Path $extractTmp) { Remove-Item $extractTmp -Recurse -Force }
    Expand-Archive -LiteralPath $qpdfZip -DestinationPath $extractTmp -Force
    New-Item -ItemType Directory -Force -Path (Join-Path $DepsX86 "qpdf") | Out-Null
    Copy-Item (Join-Path $extractTmp "qpdf-11.10.1-msvc32\*") (Join-Path $DepsX86 "qpdf") -Recurse -Force
    Remove-Item $extractTmp -Recurse -Force
}

# 3. Qt 5.15.2 (win32_msvc2019 + qtimageformats) via isolated project-local aqtinstall
$qtDir = Join-Path $DepsX86 "qt"
$qtMarker = Join-Path $qtDir "5.15.2\msvc2019\bin\qmake.exe"
if (-not (Test-Path -LiteralPath $qtMarker)) {
    if (-not (Test-Path (Join-Path $AqtVenv "Scripts\aqt.exe"))) {
        Write-Host "Creating isolated .cache\aqt_venv and installing aqtinstall..." -ForegroundColor Cyan
        & python -m venv $AqtVenv
        if ($LASTEXITCODE -ne 0) { throw "Failed creating aqt venv" }
        & (Join-Path $AqtVenv "Scripts\pip.exe") install --quiet aqtinstall
        if ($LASTEXITCODE -ne 0) { throw "Failed installing aqtinstall" }
    }
    New-Item -ItemType Directory -Force -Path $qtDir | Out-Null
    Write-Host "Downloading Qt 5.15.2 win32_msvc2019 into deps\x86\qt ..." -ForegroundColor Cyan
    & (Join-Path $AqtVenv "Scripts\aqt.exe") install-qt windows desktop 5.15.2 win32_msvc2019 -O $qtDir
    if ($LASTEXITCODE -ne 0) { throw "Failed downloading Qt 5.15.2 win32_msvc2019" }
} else {
    Write-Host "Qt 5.15.2 win32_msvc2019 already installed." -ForegroundColor DarkGray
}

Write-Host ""
Write-Host "=== x86 DEPENDENCIES READY ===" -ForegroundColor Green
Write-Host "  PDFium x86 SHA256 : $hPdf"
Write-Host "  QPDF x86 SHA256   : $hQpdf"
Write-Host "  Qt 5.15.2 x86     : $qtDir\5.15.2\msvc2019"
