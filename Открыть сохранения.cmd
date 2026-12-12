@echo off
setlocal
if not defined NC_USERDATA set "NC_USERDATA=%LOCALAPPDATA%\NoContent"
set "NC_SESSIONS=%NC_USERDATA%\sessions"
if not exist "%NC_SESSIONS%\" mkdir "%NC_SESSIONS%"
if not exist "%NC_SESSIONS%\" exit /b 1
start "" explorer.exe "%NC_SESSIONS%"
