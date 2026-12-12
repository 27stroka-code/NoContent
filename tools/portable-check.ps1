param([switch]$Full)
$ErrorActionPreference='Stop'
$packageDir=Split-Path $PSScriptRoot -Parent
if(!(Test-Path -LiteralPath (Join-Path $packageDir 'nocontent.portable'))){throw 'Run this tool inside the portable NoContent folder.'}
$previousData=$env:NC_USERDATA
$testData=Join-Path ([IO.Path]::GetTempPath()) ('NoContent-check-'+[guid]::NewGuid().ToString('N'))
try {
    $env:NC_USERDATA=$testData
    foreach($relative in @('NoContent.exe','renderers\vulkan\NoContent.exe')){
        $exe=Join-Path $packageDir $relative
        $runtime=Split-Path $exe -Parent
        $checks=if($Full){@('--launcher-smoke','--physics-smoke','--events-smoke','--sandbox-smoke','--ultrakill-smoke','--workspace-smoke','--terminal-smoke','--lighting-smoke --preview-room 25')}else{@('--smoke')}
        foreach($argument in $checks){
            $marker=Join-Path $runtime $(if($argument -eq '--launcher-smoke'){'launcher-smoke.ok'}else{'smoke.ok'})
            if(Test-Path -LiteralPath $marker){Remove-Item -LiteralPath $marker}
            $process=Start-Process -FilePath $exe -ArgumentList $argument -WorkingDirectory $env:TEMP -WindowStyle Hidden -PassThru
            if(!$process.WaitForExit(60000)){Stop-Process -Id $process.Id;throw "Timeout: $relative $argument"}
            if($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $marker)){throw "Check failed: $relative $argument. See logs beside the executable."}
            $errorPath=Join-Path $runtime 'nocontent-errors.log'
            if((Get-Content -LiteralPath $errorPath -Raw) -match '\[ERROR\]'){throw "Runtime error: $relative $argument"}
            if($argument -eq '--sandbox-smoke'){
                $log=Get-Content -LiteralPath (Join-Path $runtime 'nocontent.log') -Raw
                foreach($mask in 1..7){if($log -notmatch "\[SANDBOX\] combination=$mask public_lua_real_jolt_cleanup=ok"){throw "Missing sandbox case $mask"}}
            }
            Write-Output "PASS $relative $argument"
        }
    }
    Write-Output "Check saves are isolated in $testData; your own sessions were not changed."
} finally {$env:NC_USERDATA=$previousData}
