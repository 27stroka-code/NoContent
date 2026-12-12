@echo off
setlocal
pushd "%~dp0"
if not defined NC_USERDATA if exist "%~dp0nocontent.portable" (
    findstr /x /c:"NoContent legacy Blender Import portable" "%~dp0nocontent.portable" >nul 2>&1 && set "NC_USERDATA=%~dp0..\userdata"
    findstr /x /c:"NoContent clean runtime v1" "%~dp0nocontent.portable" >nul 2>&1 && set "NC_USERDATA=%LOCALAPPDATA%\NoContent-Clean"
)
if not defined NC_USERDATA set "NC_USERDATA=%LOCALAPPDATA%\NoContent"
if not exist "%NC_USERDATA%\logs" mkdir "%NC_USERDATA%\logs"
if exist "%NC_USERDATA%\logs" (start "" explorer.exe "%NC_USERDATA%\logs") else (start "" explorer.exe "%~dp0")
popd
