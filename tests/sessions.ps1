param([ValidateSet('gl','vk')][string]$Backend='gl',
      [ValidateSet('Debug','Release')][string]$Config='Debug',
      [string]$PreviewReference,
      [string]$Runtime)
$ErrorActionPreference='Stop'
$projectDir=Split-Path $PSScriptRoot -Parent
$launcherRuntime=Join-Path (Split-Path $projectDir -Parent) "NoContent-build\doriax085\$Backend\$Config"
$runtime=if($Runtime){(Resolve-Path -LiteralPath $Runtime).Path}else{$launcherRuntime}
$testRoot=Join-Path (Split-Path $runtime -Parent) ('session-qa-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $testRoot | Out-Null
$previousData=$env:NC_USERDATA
try {
    $env:NC_USERDATA=$testRoot
    function Invoke-Game([string[]]$GameArguments,[string]$Marker,[string]$Label,[string]$ExecutableRoot=$runtime) {
        $markerPath=Join-Path $ExecutableRoot $Marker
        if(Test-Path -LiteralPath $markerPath){Remove-Item -LiteralPath $markerPath}
        $process=Start-Process -FilePath "$ExecutableRoot\NoContent.exe" -ArgumentList $GameArguments -WorkingDirectory $ExecutableRoot -WindowStyle Hidden -PassThru
        if(!$process.WaitForExit(30000)){Stop-Process -Id $process.Id;throw "Timeout: $Label"}
        if($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $markerPath)){throw "Failed: $Label; inspect $testRoot logs"}
        $logRoot=if(Test-Path -LiteralPath "$testRoot\logs\nocontent.log"){"$testRoot\logs"}else{$ExecutableRoot}
        $errors=Get-Content -LiteralPath "$logRoot\nocontent-errors.log" -Raw
        if($errors -match '\[ERROR\]'){throw $errors}
        Copy-Item -LiteralPath "$logRoot\nocontent.log" -Destination "$testRoot\menu-$Backend-$Label.log"
        Write-Output "PASS $Backend $Label"
    }
    Invoke-Game @('--launcher-smoke') 'launcher-smoke.ok' 'windows' $launcherRuntime
    $settings=@{version=1;volume=35;sensitivity=1.25;width=960;height=540;fullscreen=$false;vsync=$false;language='en';backend=$Backend}
    $settings | ConvertTo-Json | Set-Content -LiteralPath "$testRoot\settings.json" -Encoding UTF8
    Invoke-Game @('--session-smoke') 'session-smoke.ok' 'create'
    $sessionId=Get-Content -LiteralPath "$runtime\session-smoke.ok" -Raw
    $savePath="$testRoot\sessions\$sessionId\session.json"
    $save=Get-Content -LiteralPath $savePath -Raw | ConvertFrom-Json
    if(!$save.has_snapshot -or $save.entities.Count -ne 1 -or $save.room.x -ne 20 -or $save.room.y -ne 6 -or $save.room.z -ne 24){throw 'Snapshot did not persist world/room'}
    $preview=Join-Path $testRoot "sessions\$sessionId\preview.png"
    if(!(Test-Path -LiteralPath $preview)){throw 'Missing real game preview'}
    & "$PSScriptRoot\preview.ps1" -Image $preview -Reference $PreviewReference
    $previewHash=(Get-FileHash -LiteralPath $preview).Hash
    $save.mods=@('physics');$save.autosave_minutes=10
    $save | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $savePath -Encoding UTF8
    Invoke-Game @('--session-smoke','--session',$sessionId) 'session-smoke.ok' 'resume'
    $log=Get-Content -LiteralPath "$testRoot\menu-$Backend-resume.log" -Raw
    if($log -notmatch '\[SESSION_TEST\] restored=1' -or $log -match '\[MOD\] active event_demo' -or $log -notmatch '\[DISPLAY\] vsync=off'){throw 'Resume/selected mods/VSync failed'}
    if((Get-FileHash -LiteralPath "$testRoot\sessions\$sessionId\preview.png").Hash -ne $previewHash){throw 'First-exit preview was overwritten'}
    Invoke-Game @('--session-smoke','--open-room') 'session-smoke.ok' 'open-room'
    Invoke-Game @('--session-smoke','--world-smoke') 'session-smoke.ok' 'mod-world'
    $worldId=Get-Content -LiteralPath "$runtime\session-smoke.ok" -Raw
    $world=Get-Content -LiteralPath "$testRoot\sessions\$worldId\session.json" -Raw | ConvertFrom-Json
    if($world.world_type -ne 'mod' -or $world.entities.Count -ne 2 -or $world.mods.Count -ne 1){throw 'Mod world not populated'}
    Write-Output "Evidence userdata: $testRoot"
} finally {$env:NC_USERDATA=$previousData}
