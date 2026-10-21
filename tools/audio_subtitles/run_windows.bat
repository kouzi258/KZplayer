@echo off
cd /d "%~dp0"
if exist ".venv\Scripts\python.exe" (
    ".venv\Scripts\python.exe" subtitle_tool.py
) else (
    echo Dependencies are not installed. Run install_windows.bat first.
    pause
    exit /b 1
)
if errorlevel 1 pause
