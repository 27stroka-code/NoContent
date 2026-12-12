param([string]$Root=(Split-Path $PSScriptRoot -Parent),[ValidateSet('gl','vk')][string]$Backend='gl')
$ErrorActionPreference='Stop'
$parkourRoot=[IO.Path]::GetFullPath($Root)
$parkourData=Join-Path $parkourRoot 'userdata-parkour'
$parkourSession=Join-Path $parkourData 'sessions\parkour'
New-Item -ItemType Directory -Path $parkourSession -Force | Out-Null
if(!(Test-Path -LiteralPath "$parkourSession\session.json")){Copy-Item -LiteralPath "$PSScriptRoot\parkour-session.json" -Destination "$parkourSession\session.json"}
if(!(Test-Path -LiteralPath "$parkourData\settings.json")){
 @{version=1;volume=65;sensitivity=1;backend=$Backend;language='ru';width=1920;height=1080;fullscreen=$true;vsync=$true;world_gi=0;gi_smoothing=0;taa=$true;cinematic_post=$false}|ConvertTo-Json|Set-Content -LiteralPath "$parkourData\settings.json" -Encoding UTF8
}
$parkourSettings=Get-Content -LiteralPath "$parkourData\settings.json" -Raw | ConvertFrom-Json
$parkourSettings.backend=$Backend
$parkourSettings|ConvertTo-Json -Depth 16|Set-Content -LiteralPath "$parkourData\settings.json" -Encoding UTF8
$env:NC_USERDATA=$parkourData
$parkourExe=if($Backend -eq 'vk'){Join-Path $parkourRoot 'renderers\vulkan\NoContent.exe'}else{Join-Path $parkourRoot 'NoContent.exe'}
Start-Process -FilePath $parkourExe -WorkingDirectory $parkourRoot -ArgumentList @('--session','parkour') -WindowStyle Normal
