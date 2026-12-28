<#
.SYNOPSIS
    Packages PDF Studio v2.0.0 as a portable Windows x64 zip and (if Inno Setup is found)
    compiles installer/installer.iss into out/pdf_studio_setup.exe.
#>
[CmdletBinding()]
param(
    [string]$Version = "2.0.0"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $Root "build\release"
$OutDir = Join-Path $Root "out"
$PortableDir = Join-Path $OutDir "PdfStudio-v$Version-win64-portable"
$ZipPath = Join-Path $OutDir "PdfStudio-v$Version-win64-portable.zip"

if (-not (Test-Path (Join-Path $BuildDir "PdfStudio.exe"))) {
    throw "Release executable not found at $BuildDir\PdfStudio.exe. Run build.bat first."
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if (Test-Path $PortableDir) { Remove-Item -LiteralPath $PortableDir -Recurse -Force }
if (Test-Path $ZipPath) { Remove-Item -LiteralPath $ZipPath -Force }

New-Item -ItemType Directory -Force -Path $PortableDir | Out-Null

# Copy compiled app + deployed runtime DLLs & Qt plugins (exclude tests/benchmarks/pdb/lib/cmake scratch)
$ExcludeNames = @(
    "PdfStudioTests.exe",
    "PdfStudioBench.exe",
    "vc_redist.x64.exe",
    "CMakeFiles",
    "googletest",
    "Testing",
    "PdfStudio_autogen",
    "pdfstudio_core_autogen",
    "PdfStudioTests_autogen",
    "PdfStudioBench_autogen"
)

Get-ChildItem -LiteralPath $BuildDir | Where-Object {
    $name = $_.Name
    if ($ExcludeNames -contains $name) { return $false }
    if ($name -match '\.(lib|pdb|exp|ilk|cmake|txt|json|ninja|ninja_deps|ninja_log)$') { return $false }
    if ($name -eq "CMakeCache.txt" -or $name -eq "build.ninja" -or $name -eq "CTestTestfile.cmake") { return $false }
    return $true
} | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $PortableDir -Recurse -Force
}

Copy-Item -LiteralPath (Join-Path $Root "THIRD_PARTY_LICENSES.txt") -Destination $PortableDir -Force
Copy-Item -LiteralPath (Join-Path $Root "README.md") -Destination $PortableDir -Force

# Create portable zip archive
Compress-Archive -Path "$PortableDir\*" -DestinationPath $ZipPath -CompressionLevel Optimal -Force
Write-Host "Portable package created: $ZipPath" -ForegroundColor Green

# Compile Inno Setup installer if ISCC.exe is installed
$isccCandidates = @(
    "$env:ProgramFiles(x86)\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
)
$iscc = $isccCandidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $iscc) {
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
}

if ($iscc) {
    Write-Host "Compiling Inno Setup installer with $iscc ..." -ForegroundColor Cyan
    & $iscc (Join-Path $Root "installer\installer.iss")
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup compilation failed." }
    Write-Host "Setup installer created: $OutDir\pdf_studio_setup.exe" -ForegroundColor Green
} else {
    Write-Host "ISCC.exe not found on PATH / standard paths." -ForegroundColor Yellow
    Write-Host "Open installer\installer.iss in Inno Setup Compiler and click Compile to generate out\pdf_studio_setup.exe." -ForegroundColor Yellow
}
