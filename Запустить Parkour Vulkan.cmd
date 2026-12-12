@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\Start-Parkour.ps1" -Backend vk
exit /b %errorlevel%
