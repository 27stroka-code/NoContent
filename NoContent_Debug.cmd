@echo off
setlocal
pushd "%~dp0"
if not exist "%~dp0NoContent.exe" (
    echo NoContent.exe was not found next to this script.
    pause
    exit /b 2
)
if not defined NC_USERDATA if exist "%~dp0nocontent.portable" (
    findstr /x /c:"NoContent legacy Blender Import portable" "%~dp0nocontent.portable" >nul 2>&1 && set "NC_USERDATA=%~dp0..\userdata"
    findstr /x /c:"NoContent clean runtime v1" "%~dp0nocontent.portable" >nul 2>&1 && set "NC_USERDATA=%LOCALAPPDATA%\NoContent-Clean"
)
start "" /wait "%~dp0NoContent.exe" --debug %*
set "ncds_result=%errorlevel%"
popd
echo NoContent exited with code %ncds_result%.
echo Use "Open Logs.cmd" to view the logs and reports.
pause
exit /b %ncds_result%
