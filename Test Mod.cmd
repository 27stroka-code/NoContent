@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\ModdingKit.ps1" -Action Test %*
if errorlevel 1 pause
