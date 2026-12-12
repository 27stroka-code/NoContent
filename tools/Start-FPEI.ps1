param([string]$Root=(Split-Path $PSScriptRoot -Parent),[ValidateSet('gl','vk')][string]$Backend='gl')
$ErrorActionPreference='Stop'
$plotRoot=[IO.Path]::GetFullPath($Root)
$plotData=Join-Path $plotRoot 'userdata-fpei'
$plotSession=Join-Path $plotData 'sessions\fpei'
New-Item -ItemType Directory -Path $plotSession -Force | Out-Null
if(!(Test-Path -LiteralPath "$plotSession\session.json")){Copy-Item -LiteralPath "$PSScriptRoot\fpei-session.json" -Destination "$plotSession\session.json"}
if(!(Test-Path -LiteralPath "$plotData\settings.json")){
 @{version=1;volume=65;sensitivity=1;backend=$Backend;language='ru';width=1920;height=1080;fullscreen=$true;vsync=$true;world_gi=1;gi_smoothing=1;taa=$true}|ConvertTo-Json|Set-Content -LiteralPath "$plotData\settings.json" -Encoding UTF8
}
$plotSettings=Get-Content -LiteralPath "$plotData\settings.json" -Raw | ConvertFrom-Json
$plotSettings.backend=$Backend
$plotSettings | ConvertTo-Json -Depth 16 | Set-Content -LiteralPath "$plotData\settings.json" -Encoding UTF8
$env:NC_USERDATA=$plotData
$plotExe=if($Backend -eq 'vk'){Join-Path $plotRoot 'renderers\vulkan\NoContent.exe'}else{Join-Path $plotRoot 'NoContent.exe'}
Start-Process -FilePath $plotExe -WorkingDirectory $plotRoot -ArgumentList @('--session','fpei') -WindowStyle Normal
