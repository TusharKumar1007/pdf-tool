<#
.SYNOPSIS
    Safe, preview-first cleanup script for project-specific development dependencies.

.DESCRIPTION
    By default, runs in DRY-RUN (preview) mode and deletes NOTHING.
    Pass -Execute to actually remove project-local build artifacts, downloaded SDKs,
    portable tools, and caches inside this repository.

    NEVER touches:
      - Source code (src/, legacy/, tests/, docs/, scripts/)
      - Git history (.git/)
      - User documents
      - Pre-existing software (Python, Git, Rust, VS Code, etc.)
      - Shared system tools (VS 2022 Build Tools) without explicit manual confirmation

.EXAMPLE
    pwsh -File scripts/cleanup-development-environment.ps1
    pwsh -File scripts/cleanup-development-environment.ps1 -Execute
#>

[CmdletBinding()]
param(
    [switch]$Execute,
    [switch]$IncludeVenvCache
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# Resolve repository root relative to this script (never use broad wildcards)
$ProjectRoot = Split-Path -Parent $PSScriptRoot
if (-not (Test-Path (Join-Path $ProjectRoot ".git"))) {
    Write-Error "Safety check failed: '$ProjectRoot' does not look like a git repository root. Aborting."
    exit 1
}

Write-Host "=====================================================" -ForegroundColor Cyan
Write-Host " PDF App - Development Environment Cleanup" -ForegroundColor Cyan
Write-Host " Project Root: $ProjectRoot" -ForegroundColor Cyan
if ($Execute) {
    Write-Host " Mode: EXECUTE (will remove listed project-local paths)" -ForegroundColor Yellow
} else {
    Write-Host " Mode: PREVIEW / DRY-RUN (nothing will be deleted)" -ForegroundColor Green
}
Write-Host "=====================================================" -ForegroundColor Cyan
Write-Host ""

# 1. Explicit allow-list of project-local directories ONLY
$TargetDirs = @(
    @{ Path = (Join-Path $ProjectRoot "build");   Desc = "CMake build artifacts" },
    @{ Path = (Join-Path $ProjectRoot "out");     Desc = "Packaged/installer output" },
    @{ Path = (Join-Path $ProjectRoot "deps");    Desc = "Project-local SDKs/libs (Qt6, PDFium, QPDF, spdlog, GTest)" },
    @{ Path = (Join-Path $ProjectRoot "tools");   Desc = "Project-local portable tools (CMake, Ninja, aqt-venv)" },
    @{ Path = (Join-Path $ProjectRoot ".cache");  Desc = "Project-local download/build cache" }
)

if ($IncludeVenvCache) {
    $TargetDirs += @{ Path = (Join-Path $ProjectRoot "pdfenv"); Desc = "Legacy Python 32-bit venv (recreatable from requirements.txt)" }
}

function Get-DirectorySizeMB([string]$DirPath) {
    if (-not (Test-Path -LiteralPath $DirPath)) { return 0 }
    $sum = (Get-ChildItem -LiteralPath $DirPath -Recurse -Force -ErrorAction SilentlyContinue |
            Measure-Object -Property Length -Sum).Sum
    if ($null -eq $sum) { return 0 }
    return [math]::Round($sum / 1MB, 2)
}

Write-Host "1. Project-local directories targeted:" -ForegroundColor White
$FoundAny = $false
foreach ($item in $TargetDirs) {
    $exists = Test-Path -LiteralPath $item.Path
    if ($exists) {
        $FoundAny = $true
        $sizeMB = Get-DirectorySizeMB $item.Path
        Write-Host ("  [FOUND]   {0} ({1} MB) — {2}" -f $item.Path, $sizeMB, $item.Desc) -ForegroundColor Yellow
    } else {
        Write-Host ("  [ABSENT]  {0} — {1}" -f $item.Path, $item.Desc) -ForegroundColor DarkGray
    }
}
Write-Host ""

# 2. Check project-specific environment variables (exact names only)
$ProjectEnvVars = @(
    "PDFAPP_QT_DIR",
    "PDFAPP_PDFIUM_DIR",
    "PDFAPP_QPDF_DIR"
)

Write-Host "2. Project-specific User environment variables:" -ForegroundColor White
$FoundEnvVars = @()
foreach ($var in $ProjectEnvVars) {
    $val = [Environment]::GetEnvironmentVariable($var, "User")
    if ($null -ne $val -and $val -ne "") {
        $FoundEnvVars += $var
        Write-Host "  [FOUND]   $var = $val" -ForegroundColor Yellow
    } else {
        Write-Host "  [ABSENT]  $var" -ForegroundColor DarkGray
    }
}
Write-Host ""

# 3. Execute removal only if -Execute is explicitly provided
if (-not $Execute) {
    Write-Host "Preview complete. No files or environment variables were modified." -ForegroundColor Green
    if ($FoundAny -or $FoundEnvVars.Count -gt 0) {
        Write-Host "To remove the [FOUND] project-local items above, run:" -ForegroundColor Cyan
        Write-Host "  pwsh -File scripts/cleanup-development-environment.ps1 -Execute" -ForegroundColor Cyan
    }
} else {
    foreach ($item in $TargetDirs) {
        if (Test-Path -LiteralPath $item.Path) {
            Write-Host "Removing $($item.Path) ..." -ForegroundColor Yellow
            Remove-Item -LiteralPath $item.Path -Recurse -Force
        }
    }
    foreach ($var in $FoundEnvVars) {
        Write-Host "Removing User env var $var ..." -ForegroundColor Yellow
        [Environment]::SetEnvironmentVariable($var, $null, "User")
    }
    Write-Host "Project-local cleanup finished." -ForegroundColor Green
}

Write-Host ""
Write-Host "3. Shared system tools (NEVER auto-removed):" -ForegroundColor White
Write-Host "  If you installed Visual Studio 2022 Build Tools solely for this project and" -ForegroundColor DarkGray
Write-Host "  do not use MSVC for Rust/C++/other projects, you can remove it manually via:" -ForegroundColor DarkGray
Write-Host "    winget uninstall Microsoft.VisualStudio.2022.BuildTools" -ForegroundColor DarkGray
Write-Host ""
Write-Host "Preserved safely: source code, legacy/, docs/, scripts/, .git/ history." -ForegroundColor Green
