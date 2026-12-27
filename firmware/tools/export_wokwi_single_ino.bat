@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0export_wokwi_single_ino.ps1"
exit /b %ERRORLEVEL%
