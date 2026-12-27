@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0export_arduino_sketch.ps1"
exit /b %ERRORLEVEL%
