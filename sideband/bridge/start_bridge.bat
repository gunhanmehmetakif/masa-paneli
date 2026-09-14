@echo off
REM Sideband desktop bridge - panel auto-detected by USB VID (Espressif 303A).
cd /d "%~dp0"
python sideband_bridge.py %*
if errorlevel 1 pause
