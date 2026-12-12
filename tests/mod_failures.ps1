param([ValidateSet('gl','vk')][string]$Backend = 'gl')
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$runtime = Join-Path (Split-Path $projectDir -Parent) "NoContent-build\doriax085\$Backend\Debug"
$runtimeMods = [IO.Path]::GetFullPath((Join-Path $runtime 'mods'))
$fixtureIds = @('ii_bad','ii_dependent','ii_good')
$fixturePaths = @()
foreach ($fixtureId in $fixtureIds) {
    $fixturePath = [IO.Path]::GetFullPath((Join-Path $runtimeMods $fixtureId))
    if (!$fixturePath.StartsWith($runtimeMods + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Fixture outside runtime mods' }
    if (Test-Path -LiteralPath $fixturePath) { throw "Existing fixture: $fixturePath" }
    $fixturePaths += $fixturePath
}
function Write-TestMod([string]$Id, [string[]]$Dependencies, [string]$Source, [string[]]$Content = @()) {
    $fixturePath = Join-Path $runtimeMods $Id
    New-Item -ItemType Directory -Path (Join-Path $fixturePath 'client') -Force | Out-Null
    $manifest = @{id=$Id;version='0.1.0';apiVersion=1;dependencies=@($Dependencies);clientEntry='client/main.lua';content=@($Content)}
    [IO.File]::WriteAllText((Join-Path $fixturePath 'manifest.json'), ($manifest | ConvertTo-Json -Compress), [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $fixturePath 'client/main.lua'), $Source, [Text.UTF8Encoding]::new($false))
}
$good = @'
local id
local checked_update=false
return {
    on_start=function() id=assert(nc.spawn('chair.stool',-5,.5,-5)) end,
    on_update=function()
        if id then assert(nc.get_entity(id)) end
        if not checked_update then print('II_HEALTHY_UPDATE');checked_update=true end
    end,
    on_action=function(action)
        if action=='interact' then
            if id then assert(nc.remove(id));id=nil end
            print('II_HEALTHY_ACTION')
        end
    end
}
'@
$dependent = @'
return {
    on_start=function()
        local id=assert(nc.spawn('chair.stool',5,.5,-5))
        print('II_OWNED='..id)
    end
}
'@
$cases = @(
    @{Name='syntax'; Type='syntax_error'; Source='this is invalid lua'; Stage='entry'},
    @{Name='start'; Type='runtime_error'; Source="return {on_start=function() nc.spawn('chair.stool',5,.5,5);error('II_START_FAILURE') end}"; Stage='on_start'},
    @{Name='runtime'; Type='runtime_error'; Source="local n=0;return {on_start=function() local id=assert(nc.spawn('chair.stool',5,.5,5));print('II_OWNED='..id) end,on_update=function() n=n+1;if n==12 then error('II_RUNTIME_FAILURE') end end}"; Stage='on_update'},
    @{Name='action'; Type='runtime_error'; Source="return {on_start=function() local id=assert(nc.spawn('chair.stool',5,.5,5));print('II_OWNED='..id) end,on_action=function() error('II_ACTION_FAILURE') end}"; Stage='on_action'},
    @{Name='instructions'; Type='instruction_limit'; Source='return {on_start=function() while true do end end}'; Stage='on_start'},
    @{Name='memory'; Type='memory_limit'; Source="return {on_start=function() local x=string.rep('x',16*1024*1024) end}"; Stage='on_start'},
    @{Name='world_bounds'; Type='world_bounds'; Source="return {on_start=function() local id=assert(nc.spawn('physics.bouncy_ball',1000,1,0));print('II_OWNED='..id);assert(nc.set_velocity(id,10,0,0)) end}"; Stage='world_update'},
    @{Name='finalizer'; Type='runtime_error'; Source='return setmetatable({}, {__gc=function() while true do end end})'; Stage='entry'},
    @{Name='texture'; Type='resource_error'; Source="return {on_start=function() local id=assert(nc.spawn('ii_bad.box',5,.5,5));print('II_OWNED='..id) end}"; Stage='render'}
)
try {
    foreach ($case in $cases) {
        Write-TestMod 'ii_good' @() $good
        if ($case.Name -eq 'texture') {
            Write-TestMod 'ii_bad' @() $case.Source @('ii_bad.box')
            $badRoot = Join-Path $runtimeMods 'ii_bad'
            New-Item -ItemType Directory -Path "$badRoot\server","$badRoot\textures" -Force | Out-Null
            [IO.File]::WriteAllText("$badRoot\server\prefabs.json", '{"ii_bad.box":{"label":"Broken texture","parts":[{"size":[1,1,1],"texture":"textures/broken.png"}]}}')
            [IO.File]::WriteAllText("$badRoot\textures\broken.png", 'not an image')
        } else {
            Write-TestMod 'ii_bad' @() $case.Source
        }
        Write-TestMod 'ii_dependent' @('ii_bad') $dependent
        & "$projectDir\tests\smoke.ps1" -Backend $Backend
        $diagnostics = @(Get-Content -LiteralPath "$runtime\mod-diagnostics.jsonl" | ForEach-Object { $_ | ConvertFrom-Json })
        $bad = @($diagnostics | Where-Object mod_id -eq 'ii_bad')
        $dep = @($diagnostics | Where-Object mod_id -eq 'ii_dependent')
        if ($bad.Count -ne 1 -or $bad[0].type -ne $case.Type -or $bad[0].stage -ne $case.Stage -or !$bad[0].disabled) {
            throw "Missing bad-mod diagnostic for $($case.Name)"
        }
        if ($dep.Count -ne 1 -or $dep[0].type -ne 'dependency_error' -or !$dep[0].disabled) { throw 'Dependent not disabled' }
        if (@($diagnostics | Where-Object mod_id -eq 'ii_good').Count) { throw 'Independent mod disabled' }
        if ($case.Name -eq 'syntax' -and $bad[0].line -lt 1) { throw 'Syntax line missing' }
        $log = Get-Content -LiteralPath "$runtime\nocontent.log" -Raw
        if ($log -notmatch 'II_HEALTHY_UPDATE' -or $log -notmatch 'II_HEALTHY_ACTION' -or $log -notmatch '\[MOD_RESOURCE\] world=1 physics=1 rendered=1') {
            throw "Independent execution or resource cleanup failed for $($case.Name)"
        }
        foreach ($owned in [regex]::Matches($log, '\[MOD_PRINT\] ii_(bad|dependent): II_OWNED=(\d+)')) {
            $entityId = $owned.Groups[2].Value
            if ($log -notmatch "\[REMOVE\] entity=$entityId result=ok") { throw 'Owned physical entity survived disable' }
            if ($case.Name -in @('runtime','action') -and $log -notmatch "\[VIEW\] removed entity=$entityId\b") { throw 'Owned visual survived disable' }
        }
        Copy-Item -LiteralPath "$runtime\nocontent.log" -Destination "$projectDir\docs\evidence\stage-II-$Backend-$($case.Name).log"
        Copy-Item -LiteralPath "$runtime\mod-diagnostics.jsonl" -Destination "$projectDir\docs\evidence\stage-II-$Backend-$($case.Name).jsonl"
        Write-Output "PASS $Backend stage_II $($case.Name): game alive, independent callbacks, dependent disabled, resources cleaned."
        # Remove only the explicitly checked temporary test directories, never user mods.
        foreach ($fixturePath in $fixturePaths) {
            $resolvedFixture = [IO.Path]::GetFullPath($fixturePath)
            if (!$resolvedFixture.StartsWith($runtimeMods + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe cleanup path' }
            if (Test-Path -LiteralPath $resolvedFixture) { Remove-Item -LiteralPath $resolvedFixture -Recurse -Force }
        }
    }
} finally {
    foreach ($fixturePath in $fixturePaths) {
        $resolvedFixture = [IO.Path]::GetFullPath($fixturePath)
        if (!$resolvedFixture.StartsWith($runtimeMods + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe cleanup path' }
        if (Test-Path -LiteralPath $resolvedFixture) { Remove-Item -LiteralPath $resolvedFixture -Recurse -Force }
    }
}
