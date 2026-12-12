@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\dev.ps1" -Action build -Backend vk
exit /b %errorlevel%
