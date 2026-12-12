@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\dev.ps1" -Action run -Backend gl
exit /b %errorlevel%
