param([ValidateSet('gl','vk')][string]$Backend='gl',[string]$Runtime='', [string]$Size='1280x720')
$ErrorActionPreference='Stop'
$taskProject=Split-Path $PSScriptRoot -Parent
if(!$Runtime){$Runtime=Join-Path (Split-Path $taskProject -Parent) "NoContent-build\$Backend\Release"}
$taskEvidence=Join-Path $taskProject 'docs\evidence\terminal'
New-Item -ItemType Directory -Path $taskEvidence -Force | Out-Null
$taskPreviousSize=$env:NC_TEST_SIZE
try{
    $env:NC_TEST_SIZE=$Size
    $taskImageRoot=$Runtime
    $taskCandidate=[IO.Path]::GetFullPath($Runtime)
    for($taskLevel=0;$taskLevel -lt 4;$taskLevel++){
        if(Test-Path -LiteralPath (Join-Path $taskCandidate 'nocontent.portable')){$taskImageRoot=$taskCandidate;break}
        $taskCandidate=Split-Path $taskCandidate -Parent
        if(!$taskCandidate){break}
    }
    $taskImage=Join-Path $taskImageRoot 'room-preview.png'
    if(Test-Path -LiteralPath $taskImage){Remove-Item -LiteralPath $taskImage}
    $taskMarker=Join-Path $Runtime 'smoke.ok'
    if(Test-Path -LiteralPath $taskMarker){Remove-Item -LiteralPath $taskMarker}
    $taskProcess=Start-Process -FilePath (Join-Path $Runtime 'NoContent.exe') -ArgumentList '--terminal-smoke','--legacy','--gi','off' -WorkingDirectory $env:TEMP -WindowStyle Hidden -PassThru
    if(!$taskProcess.WaitForExit(45000)){Stop-Process -Id $taskProcess.Id;throw 'Terminal smoke timeout'}
    $taskLog=Get-Content -LiteralPath (Join-Path $Runtime 'nocontent.log') -Raw
    if($taskProcess.ExitCode -ne 0 -or !(Test-Path -LiteralPath $taskMarker) -or $taskLog -notmatch '\[TERMINAL_SMOKE\].*=PASS'){throw "Terminal $Backend failed. See logs in $Runtime"}
    if($taskLog -notmatch '\[WORKSPACE_SMOKE\] engine_native_mouse_dock_toggle=PASS' -or $taskLog -notmatch '\[TERMINAL\] engine_native_mouse_icon_window_file_buttons=PASS'){throw 'Native engine mouse routing was not verified'}
    if((Get-Content -LiteralPath (Join-Path $Runtime 'nocontent-errors.log') -Raw) -match '\[ERROR\]'){throw "Terminal $Backend runtime error"}
    $taskSaved=[regex]::Match($taskLog,'\[SESSION\] saved=([a-zA-Z0-9_]+)')
    if(!$taskSaved.Success){throw 'Terminal test session was not saved on process exit'}
    $taskSource=Join-Path $Runtime ("terminal-qa\sessions\"+$taskSaved.Groups[1].Value+'\terminal\scripts\scenario.cpp')
    if(!(Test-Path -LiteralPath $taskSource) -or (Get-Content -LiteralPath $taskSource -Raw) -notmatch 'struct Scenario'){throw 'Terminal source did not survive game process exit'}
    Copy-Item -LiteralPath (Join-Path $Runtime 'nocontent.log') -Destination (Join-Path $taskEvidence "terminal-$Backend-$Size.log")
    Copy-Item -LiteralPath $taskImage -Destination (Join-Path $taskEvidence "terminal-$Backend-$Size.png")
    Write-Output "PASS Terminal $Backend ${Size}: actual disk, GUI/editor, input isolation, render and cleanup."
}finally{$env:NC_TEST_SIZE=$taskPreviousSize}
