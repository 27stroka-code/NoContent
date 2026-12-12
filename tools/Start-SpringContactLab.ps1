param([string]$Root=(Split-Path $PSScriptRoot -Parent))
$ErrorActionPreference='Stop'
$contactRoot=[IO.Path]::GetFullPath($Root)
$contactData=Join-Path $contactRoot 'userdata-spring-contact'
$contactSession=Join-Path $contactData 'sessions\contact'
New-Item -ItemType Directory -Path $contactSession -Force | Out-Null
if(!(Test-Path -LiteralPath "$contactSession\session.json")){Copy-Item -LiteralPath "$PSScriptRoot\spring-contact-session.json" -Destination "$contactSession\session.json"}
if(!(Test-Path -LiteralPath "$contactData\settings.json")){
 @{version=1;volume=50;sensitivity=1;backend='gl';language='ru';width=1920;height=1080;fullscreen=$true;vsync=$true;world_gi=0;gi_smoothing=0;taa=$true}|ConvertTo-Json|Set-Content -LiteralPath "$contactData\settings.json" -Encoding UTF8
}
$env:NC_USERDATA=$contactData
Start-Process -FilePath "$contactRoot\NoContent.exe" -WorkingDirectory $contactRoot -ArgumentList @('--session','contact')
