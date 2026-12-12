param([string]$Root=(Split-Path $PSScriptRoot -Parent),[switch]$Inspector)
$ErrorActionPreference='Stop'
$physicsExamRoot=[IO.Path]::GetFullPath($Root)
$physicsExamData=Join-Path $physicsExamRoot $(if($Inspector){'userdata-physics-inspector'}else{'userdata-physics-exam'})
$physicsExamSession=Join-Path $physicsExamData 'sessions\exam'
New-Item -ItemType Directory -Path $physicsExamSession -Force | Out-Null
if(!(Test-Path -LiteralPath "$physicsExamSession\session.json")){
    if($Inspector){
        $physicsInspectorConfig=Get-Content -LiteralPath "$PSScriptRoot\physics-exam-session.json" -Raw -Encoding UTF8 | ConvertFrom-Json
        $physicsInspectorConfig.mods=@($physicsInspectorConfig.mods)+@('physics_inspector')
        $physicsInspectorConfig | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath "$physicsExamSession\session.json" -Encoding UTF8
    }else{
        Copy-Item -LiteralPath "$PSScriptRoot\physics-exam-session.json" -Destination "$physicsExamSession\session.json"
    }
}
if(!(Test-Path -LiteralPath "$physicsExamData\settings.json")){
    $physicsExamSettings=@{version=1;volume=50;sensitivity=1;backend='gl';language='ru';width=1920;height=1080;fullscreen=$true;vsync=$true;world_gi=1;gi_execution='cpu';gi_light_rays=16;gi_smoothing=1;taa=$true}
    $physicsExamSettings | ConvertTo-Json | Set-Content -LiteralPath "$physicsExamData\settings.json" -Encoding UTF8
}
$env:NC_USERDATA=$physicsExamData
# The user explicitly launches a visible fullscreen game with this helper.
Start-Process -FilePath "$physicsExamRoot\NoContent.exe" -WorkingDirectory $physicsExamRoot -ArgumentList @('--session','exam')
