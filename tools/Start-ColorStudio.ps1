param([string]$Root=(Split-Path $PSScriptRoot -Parent))
$ErrorActionPreference='Stop'
$colorStudioRoot=[IO.Path]::GetFullPath($Root)
$colorStudioData=Join-Path $colorStudioRoot 'userdata-color-studio'
$colorStudioSession=Join-Path $colorStudioData 'sessions\studio'
New-Item -ItemType Directory -Path $colorStudioSession -Force | Out-Null
if(!(Test-Path -LiteralPath "$colorStudioSession\session.json")){
    Copy-Item -LiteralPath "$PSScriptRoot\color-studio-session.json" -Destination "$colorStudioSession\session.json"
}
if(!(Test-Path -LiteralPath "$colorStudioData\settings.json")){
    $colorStudioSettings=@{version=1;volume=50;sensitivity=1;backend='gl';language='ru';width=1920;height=1080;fullscreen=$true;vsync=$true;world_gi=0;gi_execution='cpu';gi_light_rays=16;gi_smoothing=0;taa=$true}
    $colorStudioSettings | ConvertTo-Json | Set-Content -LiteralPath "$colorStudioData\settings.json" -Encoding UTF8
}
$env:NC_USERDATA=$colorStudioData
# Visible fullscreen launch is performed only when the user invokes this helper.
Start-Process -FilePath "$colorStudioRoot\NoContent.exe" -WorkingDirectory $colorStudioRoot -ArgumentList @('--session','studio')
