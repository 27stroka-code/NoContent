param(
    [ValidateSet('gl','vk')][string]$Backend='gl',
    [ValidateSet('off','low','medium','high','ultra')][string]$Quality='medium',
    [ValidateSet('cpu','gpu_rt')][string]$Device='cpu',
    [switch]$Dynamic,[switch]$Turn,[double]$Room=16,
    [ValidateRange(-1,3)][int]$Smoothing=-1,
    [string]$Output=''
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$runtime=Join-Path (Split-Path $root -Parent) "NoContent-build\doriax085\$Backend\Release"
$exe=Join-Path $runtime 'NoContent.exe'
if(!$Output){$suffix=if($Dynamic){'-dynamic'}elseif($Turn){'-turn'}else{''};$Output=Join-Path $root "docs\evidence\world-gi\$Backend-$Quality-$Room$suffix"}
New-Item -ItemType Directory -Force $Output | Out-Null
$savedUserdata=$env:NC_USERDATA
$savedVsync=$env:NC_VSYNC
$savedProfiling=$env:NC_GI_PROFILE
$savedSmoothing=$env:NC_GI_SMOOTHING
if($Smoothing -ge 0){$env:NC_GI_SMOOTHING=[string]$Smoothing}
$env:NC_GI_PROFILE='1'
$env:NC_VSYNC='0'
$env:NC_USERDATA=Join-Path $Output 'userdata'
try{
    foreach($file in @('world-gi-evidence.json','world-gi-atlas.bin','world-gi-metrics.csv','room-preview.png','gi-resolve.png','gi-filter.png','gi-depth.png','gi-normal.png')){if(Test-Path -LiteralPath (Join-Path $runtime $file)){Remove-Item -LiteralPath (Join-Path $runtime $file)}}
    $arguments=@($(if($Backend -eq 'gl'){'--gi-preview'}else{'--gi-smoke'}),'--gi',$Quality,'--gi-device',$Device)
    if($Room -ne 16){$arguments+=@('--preview-room',([string]$Room))}
    if($Dynamic){$arguments+='--gi-dynamic'};if($Turn){$arguments+='--gi-turn'}
    $process=Start-Process -FilePath $exe -WorkingDirectory $runtime -ArgumentList $arguments -WindowStyle Hidden -PassThru
    if(!$process.WaitForExit(45000)){if($process.Path -eq $exe){$process.Kill()};throw 'World GI test timed out (only the spawned test was stopped).'}
    foreach($file in @('nocontent.log','nocontent-errors.log','world-gi-metrics.csv','world-gi-evidence.json','world-gi-atlas.bin')){if($Quality -eq 'off' -and $file -eq 'world-gi-atlas.bin'){continue};if(Test-Path -LiteralPath (Join-Path $runtime $file)){Copy-Item -LiteralPath (Join-Path $runtime $file) -Destination $Output -Force}}
    if($Backend -eq 'gl'){Copy-Item -LiteralPath (Join-Path $runtime 'room-preview.png') -Destination $Output -Force;foreach($file in @('gi-resolve.png','gi-filter.png','gi-depth.png','gi-normal.png')){if(Test-Path -LiteralPath (Join-Path $runtime $file)){Copy-Item -LiteralPath (Join-Path $runtime $file) -Destination $Output -Force}}}
    $log=Get-Content -LiteralPath (Join-Path $runtime 'nocontent.log') -Raw
    $errors=Get-Content -LiteralPath (Join-Path $runtime 'nocontent-errors.log') -Raw
    if($errors -match '\[ERROR\]' -or $log -match '\[MOD_ERROR\]' -or $log -notmatch '\[GI_SMOKE\]' -or $log -notmatch 'GI_LUA panel_spawn'){throw "World GI test failed: $errors $log"}
    if($Device -eq 'gpu_rt' -and $Quality -ne 'off' -and $log -notmatch 'mode=gpu-rt'){throw 'Requested RT GI silently fell back'}
    if($Dynamic){foreach($step in @('GI_LUA spawn','GI_LUA move','GI_LUA material_light_blue','GI_LUA light_red','GI_LUA remove')){if(!$log.Contains($step)){throw "Missing Lua transition: $step"}}}
    $rows=Import-Csv -LiteralPath (Join-Path $Output 'world-gi-metrics.csv');$valid=@($rows|Where-Object {[double]$_.frame_gpu_ms -gt 0 -and [double]$_.time_sec -gt 8})
    if(!$valid.Count){throw 'GPU timestamp results unavailable'}
    if($Dynamic -and $Quality -ne 'off'){
        $blue=@($rows|Where-Object {[double]$_.time_sec -gt 7.2 -and [double]$_.time_sec -lt 7.8})
        $red=@($rows|Where-Object {[double]$_.time_sec -gt 9.2 -and [double]$_.time_sec -lt 9.8})
        $blueR=($blue|Measure-Object irradiance_r -Average).Average;$blueB=($blue|Measure-Object irradiance_b -Average).Average
        $redR=($red|Measure-Object irradiance_r -Average).Average;$redB=($red|Measure-Object irradiance_b -Average).Average
        if(!$blue.Count -or !$red.Count -or $blueB -lt $blueR*2 -or $redR -lt $redB*2){throw 'Actual indirect irradiance did not follow the Lua blue/red light transitions'}
        [ordered]@{blue_irradiance=@($blueR,$blueB);red_irradiance=@($redR,$redB)}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $Output 'dynamic-light-check.json') -Encoding utf8
    }
    $summary=[ordered]@{backend=$Backend;quality=$Quality;dynamic=[bool]$Dynamic;turn=[bool]$Turn;room=$Room;frames=$rows.Count;gpu_frame_mean_ms=($valid|Measure-Object -Property frame_gpu_ms -Average).Average;frame_mean_ms=($valid|Measure-Object -Property frame_ms -Average).Average;local_video_bytes=($valid|Measure-Object -Property local_video_bytes -Maximum).Maximum;gi_atlas_bytes=($rows|Measure-Object -Property atlas_bytes -Maximum).Maximum;traced_rays=($rows|Measure-Object -Property rays -Sum).Sum;probes=($rows|Measure-Object -Property total_probes -Maximum).Maximum}
    $summary['fps']=1000/$summary.frame_mean_ms
    $summary|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $Output 'summary.json') -Encoding utf8
    $summary|ConvertTo-Json -Compress
}finally{$env:NC_USERDATA=$savedUserdata;$env:NC_VSYNC=$savedVsync;$env:NC_GI_PROFILE=$savedProfiling;$env:NC_GI_SMOOTHING=$savedSmoothing}
