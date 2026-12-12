param(
    [ValidateSet('gl','vk')][string]$Backend = 'gl',
    [ValidateSet('Debug','Release')][string]$Config = 'Release',
    [switch]$Physics,
    [switch]$Events,
    [switch]$Sandbox,
    [switch]$Ultrakill,
    [string]$Runtime
)
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$runtime = if ($Runtime) { (Resolve-Path -LiteralPath $Runtime).Path } else {
    Join-Path (Split-Path $projectDir -Parent) "NoContent-build\doriax085\$Backend\$Config"
}
$marker = Join-Path $runtime 'smoke.ok'
if (Test-Path -LiteralPath $marker) { Remove-Item -LiteralPath $marker }
$smokeArgument = if ($Ultrakill) { '--ultrakill-smoke' } elseif ($Sandbox) { '--sandbox-smoke' } elseif ($Events) { '--events-smoke' } elseif ($Physics) { '--physics-smoke' } else { '--smoke' }
$process = Start-Process -FilePath (Join-Path $runtime 'NoContent.exe') -ArgumentList $smokeArgument -WorkingDirectory $runtime -WindowStyle Hidden -PassThru
$logs = if ($env:NC_USERDATA) { Join-Path $env:NC_USERDATA 'logs' } else { $runtime }
if (!$process.WaitForExit(30000)) {
    Stop-Process -Id $process.Id
    throw 'Smoke timeout (30s). See nocontent.log and nocontent-errors.log beside the executable.'
}
if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $marker)) {
    $reason = Get-Content -LiteralPath (Join-Path $logs 'nocontent-errors.log') -Tail 8 -ErrorAction SilentlyContinue
    throw "Smoke failed, exit=$($process.ExitCode). Logs in $logs. $reason"
}
$errors = Get-Content -LiteralPath (Join-Path $logs 'nocontent-errors.log') -Raw
if ($errors -match '\[ERROR\]') { throw $errors }
Write-Output "PASS $Backend ${Config}: jump, crouch hitbox/mass, landing, shaders and shutdown."
if($Ultrakill){$log=Get-Content -LiteralPath (Join-Path $logs 'nocontent.log') -Raw;if($log -notmatch '\[ULTRAKILL\].*=PASS'){throw 'ULTRAKILL native verification missing'};Write-Output "PASS $Backend ${Config}: detailed meshes, no enemies/waves, no double jump, three wall jumps, slide particles, muzzle lighting, UI and cleanup."}
if($Sandbox){$log=Get-Content -LiteralPath (Join-Path $logs 'nocontent.log') -Raw;foreach($mask in 1..7){if($log -notmatch "\[SANDBOX\] combination=$mask public_lua_real_jolt_cleanup=ok"){throw "Missing sandbox combination $mask"}}if($log -notmatch '\[SANDBOX\] stage_V=PASS'){throw 'Sandbox checks incomplete'};Write-Output "PASS $Backend ${Config}: seven standalone/combined Lua sandbox configurations, grabbing, throwing, real contacts, crouch blasts and cleanup."}
if ($Events) {
    $eventsLog = Get-Content -LiteralPath (Join-Path $logs 'nocontent.log') -Raw
    foreach ($expected in @('compound_aggregation_wall_begin_end_entity_removal=ok','camera_ray_interaction_range=ok','EVENT_DEMO spawned','EVENT_DEMO impulse','EVENT_DEMO wall_contact','EVENT_DEMO wall_separated','EVENT_DEMO unloaded','real_wall_contact_unload_subscriptions_physics_visuals=ok')) {
        if ($eventsLog -notmatch [regex]::Escape($expected)) { throw "Missing actual event evidence: $expected" }
    }
    Write-Output "PASS $Backend ${Config}: named G press/release, real Jolt wall begin/end, Lua reaction, unload and complete cleanup."
}
if ($Physics) {
    $physicsLog = Get-Content -LiteralPath (Join-Path $logs 'nocontent.log') -Raw
    if ($physicsLog -notmatch '\[PHYSICS\] stage_I=PASS') { throw 'Physics checks did not complete.' }
    Write-Output "PASS $Backend ${Config}: real Jolt wall/body/player contacts, mass, fixed step, shapes, kinematic, friction, sleep, teleport and cleanup."
}
