param(
    [ValidateSet('parkour','physics','plot','balance','friction','structural')][string]$Scene = 'parkour',
    [ValidateSet('gl','vk')][string]$Backend = 'gl',
    [ValidateSet('Debug','Release')][string]$Config = 'Release',
    [switch]$Check
)
$ErrorActionPreference = 'Stop'

$projectRoot = Split-Path $PSScriptRoot -Parent
$buildRoot = Join-Path (Split-Path $projectRoot -Parent) 'NoContent-build'
$sourceExe = Join-Path $buildRoot "$Backend/$Config/NoContent.exe"
if (!(Test-Path -LiteralPath $sourceExe -PathType Leaf)) { throw "Build $Backend $Config first." }

$templates = @{ parkour='parkour-session.json'; physics='physics-exam-session.json'; plot='fpei-session.json'; balance='no-floor-session.json'; friction='physics-friction-session.json'; structural='physics-structural-session.json' }
$template = Join-Path $PSScriptRoot $templates[$Scene]
$sessionId = (Get-Content -LiteralPath $template -Raw -Encoding UTF8 | ConvertFrom-Json).id
$labRoot = Join-Path $buildRoot "dev-lab/$Backend/$Config/$Scene"
if ($Check) {
    $labRoot = Join-Path $labRoot ('check-' + [DateTime]::Now.ToString('yyyyMMdd-HHmmssfff') + '-' + $PID)
} else {
    $labRoot = Join-Path $labRoot 'interactive'
}

$userData = Join-Path $labRoot 'userdata'
$session = Join-Path $userData "sessions/$sessionId"
New-Item -ItemType Directory -Path $session -Force | Out-Null
foreach ($folder in 'assets','mods') {
    $target = Join-Path $projectRoot $folder
    $link = Join-Path $labRoot $folder
    if (!(Test-Path -LiteralPath $link)) {
        New-Item -ItemType Junction -Path $link -Target $target | Out-Null
    }
}
$exe = Join-Path $labRoot 'NoContent.exe'
Copy-Item -LiteralPath $sourceExe -Destination $exe
New-Item -ItemType File -Path (Join-Path $labRoot 'nocontent.portable') -Force | Out-Null
if (!(Test-Path -LiteralPath "$session/session.json")) {
    Copy-Item -LiteralPath $template -Destination "$session/session.json"
}
$settings = Join-Path $userData 'settings.json'
if (!(Test-Path -LiteralPath $settings)) {
    @{version=1; volume=0; sensitivity=1; backend=$Backend; language='ru'; width=1280; height=720;
      fullscreen=$false; vsync=(!$Check); world_gi=0; taa=$true} |
        ConvertTo-Json | Set-Content -LiteralPath $settings -Encoding UTF8
}

$argsForGame = @('--session', $sessionId)
if ($Check) { $argsForGame += @('--session-smoke','--session-smoke-frames','600') }
$oldUserData = $env:NC_USERDATA
try {
    $env:NC_USERDATA = $userData
    $window = if ($Check) { 'Hidden' } else { 'Normal' }
    $game = Start-Process -FilePath $exe -ArgumentList $argsForGame -WorkingDirectory $labRoot -WindowStyle $window -PassThru
} finally {
    $env:NC_USERDATA = $oldUserData
}

Write-Output "$Backend $Config / $Scene -> $labRoot"
if ($Check) {
    if (!$game.WaitForExit(30000)) {
        Stop-Process -Id $game.Id
        throw "Dev session timed out. Logs: $labRoot"
    }
    $errors = Get-Content -LiteralPath "$labRoot/nocontent-errors.log" -Raw
    $log = Get-Content -LiteralPath "$labRoot/nocontent.log" -Raw
    $markerPath = Join-Path $labRoot 'session-smoke.ok'
    if ($game.ExitCode -ne 0 -or !(Test-Path -LiteralPath $markerPath) -or
        (Get-Content -LiteralPath $markerPath -Raw) -ne $sessionId -or
        $errors -match '\[ERROR\]' -or $log -match '\[MOD_ERROR\]' -or
        $log -notmatch '\[BOOT\] game ready') {
        throw "Dev session failed. Logs: $labRoot"
    }
    Write-Output "PASS: $sessionId loaded and closed cleanly."
}
