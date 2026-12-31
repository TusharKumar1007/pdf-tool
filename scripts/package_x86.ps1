<#
.SYNOPSIS
    Packages the 32-bit (x86) Release build into a standalone portable folder and zip
    under out\PdfStudio-win32-portable.zip.
#>
[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $Root "build\x86-release"
$OutRoot = Join-Path $Root "out"
$StageDir = Join-Path $OutRoot "PdfStudio-win32-portable"
$ZipPath = Join-Path $OutRoot "PdfStudio-win32-portable.zip"

if (-not (Test-Path (Join-Path $BuildDir "PdfStudio.exe"))) {
    throw "Missing build\x86-release\PdfStudio.exe. Run scripts\build_x86.ps1 first."
}

New-Item -ItemType Directory -Force -Path $OutRoot | Out-Null
if (Test-Path $StageDir) { Remove-Item $StageDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null

# Copy runtime executable, DLLs, and Qt plugin directories
Copy-Item (Join-Path $BuildDir "PdfStudio.exe") $StageDir -Force
Copy-Item (Join-Path $BuildDir "*.dll") $StageDir -Force

# Bundle app-local x86 VC++ Redistributable CRT DLLs (msvcp140.dll, msvcp140_1.dll,
# vcruntime140.dll, concrt140.dll, etc.) so clean Windows 8.1 / 10 32-bit PCs launch
# without requiring a separate VC++ Redistributable install.
$vsRedistRoot = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Redist\MSVC"
if (Test-Path $vsRedistRoot) {
    $crtDir = Get-ChildItem $vsRedistRoot -Directory | Sort-Object Name -Descending |
        ForEach-Object { Join-Path $_.FullName "x86\Microsoft.VC143.CRT" } |
        Where-Object { Test-Path $_ } |
        Select-Object -First 1
    if ($crtDir) {
        Copy-Item (Join-Path $crtDir "*.dll") $StageDir -Force
        Write-Host "Bundled x86 VC++ CRT DLLs from: $crtDir" -ForegroundColor Cyan
    } else {
        Write-Warning "Could not locate x86\Microsoft.VC143.CRT under $vsRedistRoot"
    }
}

foreach ($sub in @("platforms", "styles", "imageformats", "iconengines", "bearer", "generic", "printsupport")) {
    $src = Join-Path $BuildDir $sub
    if (Test-Path $src) {
        Copy-Item $src (Join-Path $StageDir $sub) -Recurse -Force
    }
}

$lic = Join-Path $Root "THIRD_PARTY_LICENSES.txt"
if (Test-Path $lic) { Copy-Item $lic $StageDir -Force }

if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
Compress-Archive -Path (Join-Path $StageDir "*") -DestinationPath $ZipPath -Force
Write-Host "Portable 32-bit package created: $ZipPath" -ForegroundColor Green
Write-Host "Open installer\installer_x86.iss in Inno Setup Compiler and press F9 to build out\pdf_studio_x86_setup.exe." -ForegroundColor Yellow
