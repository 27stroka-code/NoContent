@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\ModdingKit.ps1" -Action Create %*
pause
