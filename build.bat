@echo off
setlocal

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=release"

set "TEST_FLAG="
if /I "%~2"=="test" set "TEST_FLAG=-RunTests"

echo Building PDF Studio (%CONFIG%) %TEST_FLAG% ...
pwsh -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1" -Config %CONFIG% %TEST_FLAG%
if errorlevel 1 (
    echo.
    echo Build failed!
    pause
    exit /b %errorlevel%
)

echo.
echo Build complete: build\%CONFIG%\PdfStudio.exe
endlocal
