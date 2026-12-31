@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Tools\Start-CodexMonitor.ps1"
if errorlevel 1 (
    echo Failed to start Codex Monitor.
    pause
    exit /b 1
)
exit /b 0
