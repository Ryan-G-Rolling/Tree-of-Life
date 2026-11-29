@echo off
setlocal
cd /d "%~dp0"
if not exist "deliverables\TreeOfLife.exe" (
    echo Missing deliverables\TreeOfLife.exe. Build the release first.
    pause
    exit /b 1
)
start "" /d "%~dp0deliverables" "%~dp0deliverables\TreeOfLife.exe"
