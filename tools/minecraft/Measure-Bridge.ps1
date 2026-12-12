param(
    [ValidateSet('gl','vk')][string]$Backend='gl',
    [Parameter(Mandatory=$true)][int]$JavaProcessId,
    [string]$DataDirectory='C:\NoContent-build\minecraft-test-userdata',
    [string]$JavaGameDirectory='C:\NoContent-build\minecraft-profiles\winterF',
    [string]$Output='C:\NoContent-build\minecraft-measurement'
)
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$runtime=Join-Path (Split-Path $root -Parent) "NoContent-build/$Backend/Release"
$java=Get-Process -Id $JavaProcessId
New-Item -ItemType Directory -Path $Output -Force | Out-Null
$previousData=$env:NC_USERDATA;$previousProfile=$env:NC_MC_PROFILE
try {
    $env:NC_USERDATA=$DataDirectory;$env:NC_MC_PROFILE='1'
    $p=Start-Process -FilePath (Join-Path $runtime 'NoContent.exe') -ArgumentList '--minecraft-companion-smoke --minecraft-benchmark' -WorkingDirectory $runtime -WindowStyle Hidden -PassThru
    $samples=[Collections.Generic.List[object]]::new();$timer=[Diagnostics.Stopwatch]::StartNew()
    while(!$p.WaitForExit(500)){
        if($timer.Elapsed.TotalSeconds -gt 190){Stop-Process -Id $p.Id;throw 'Benchmark timeout'}
        $p.Refresh();$java.Refresh()
        $samples.Add([pscustomobject]@{wall_s=$timer.Elapsed.TotalSeconds;cpp_cpu_s=$p.TotalProcessorTime.TotalSeconds;cpp_working_set=$p.WorkingSet64;java_cpu_s=$java.TotalProcessorTime.TotalSeconds;java_working_set=$java.WorkingSet64})
    }
    $samples | Export-Csv (Join-Path $Output 'processes.csv') -NoTypeInformation -Encoding utf8
    $samples | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $Output 'processes.json') -Encoding utf8
    foreach($name in @('minecraft-host-profile.csv','nocontent.log','nocontent-errors.log')){Copy-Item -LiteralPath (Join-Path $runtime $name) -Destination $Output}
    foreach($name in @('nocontent-render-profile.csv','nocontent-server-profile.csv','nocontent-companion-profile.csv')){Copy-Item -LiteralPath (Join-Path $JavaGameDirectory $name) -Destination $Output}
    $log=Get-Content -LiteralPath (Join-Path $Output 'nocontent.log') -Raw
    $errors=Get-Content -LiteralPath (Join-Path $Output 'nocontent-errors.log') -Raw
    if($errors -match '\[ERROR\]' -or $log -notmatch 'grant_dash_jump_fire_punch_inventory_revoke=PASS'){throw 'Benchmark verification failed; see copied logs'}
    @{backend=$Backend;javaProcess=$JavaProcessId;duration_s=$timer.Elapsed.TotalSeconds;cpu=(Get-CimInstance Win32_Processor | Select-Object -First 1 -ExpandProperty Name);os=(Get-CimInstance Win32_OperatingSystem).Caption;logicalProcessors=[Environment]::ProcessorCount;scope='Local integrated winterF world; companion installed; inactive versus active; no online or two-player acceptance'} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Output 'metadata.json') -Encoding utf8
    Write-Output "Verified measurement in $Output"
} finally {$env:NC_USERDATA=$previousData;$env:NC_MC_PROFILE=$previousProfile}
