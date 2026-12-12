param([ValidateSet('gl','vk')][string]$Backend = 'gl',[ValidateSet('Debug','Release')][string]$Config='Debug')
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$runtime = Join-Path (Split-Path $projectDir -Parent) "NoContent-build\doriax085\$Backend\$Config"
$format = if ($Backend -eq 'gl') { 'glsl410' } else { 'spirv10' }
# Only runtime copies in this build directory are changed, then restored even if a check fails.
$cases = @(
    @{File="assets\shaders\mesh_UltVc4_$format.sdat"; Pattern='mesh:Ult,Vc4'; Exit=1; Name='missing_shader'; Success=$false},
    @{File='mods\chair\manifest.json'; Pattern='missing_manifest'; Exit=0; Name='missing_manifest'; Success=$true}
)
foreach ($case in $cases) {
    $original = Join-Path $runtime $case.File
    $backup = "$original.test-disabled"
    if (Test-Path -LiteralPath $backup) { throw "Existing backup: $backup. Restore it before running this test." }
    Move-Item -LiteralPath $original -Destination $backup
    try {
        $process = Start-Process -FilePath (Join-Path $runtime 'NoContent.exe') -ArgumentList '--smoke' -WorkingDirectory $runtime -WindowStyle Hidden -PassThru
        if (!$process.WaitForExit(10000)) {
            Stop-Process -Id $process.Id
            throw "Startup did not stop for $($case.Name)"
        }
        $log = (Get-Content -LiteralPath "$runtime\nocontent.log" -Raw) + (Get-Content -LiteralPath "$runtime\nocontent-errors.log" -Raw)
        if ($process.ExitCode -ne $case.Exit -or $log -notmatch $case.Pattern -or ((Test-Path -LiteralPath "$runtime\smoke.ok") -ne $case.Success)) {
            throw "Unexpected result for $($case.Name): exit=$($process.ExitCode)"
        }
        $log | Set-Content -LiteralPath "$runtime\$($case.Name).log"
        Write-Output "PASS $Backend $($case.Name): diagnostic, expected game completion=$($case.Success)."
    } finally {
        Move-Item -LiteralPath $backup -Destination $original
    }
}
