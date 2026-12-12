param(
    [Parameter(Mandatory)][ValidateSet('Create','Test','Editor')][string]$Action,
    [string]$ModId,
    [ValidateSet('gl','vk')][string]$Backend='gl',
    [switch]$Check
)
$ErrorActionPreference = 'Stop'
$game = Split-Path $PSScriptRoot -Parent
$mods = Join-Path $game 'mods'
if (!$ModId) { $ModId = Read-Host 'Mod ID (example: my_cube)' }
$ModId = $ModId.Trim().ToLowerInvariant()
if ($ModId -cnotmatch '^[a-z][a-z0-9_]{0,57}$' -or
    $ModId -match '^(con|prn|aux|nul|com[1-9]|lpt[1-9])$') {
    throw 'Use an ID of up to 58 letters, digits or underscores starting with a letter. Avoid Windows device names.'
}
$utf8 = [Text.UTF8Encoding]::new($false)
$editorConfig = Join-Path $PSScriptRoot 'lua-ls/mod.luarc.json'

if ($Action -eq 'Editor') {
    $folder = Join-Path $mods $ModId
    if (!(Test-Path -LiteralPath (Join-Path $folder 'manifest.json') -PathType Leaf)) {
        throw "Expected an unpacked mod in $folder"
    }
    if ((Test-Path -LiteralPath (Join-Path $folder '.luarc.json')) -or
        (Test-Path -LiteralPath (Join-Path $folder '.luarc.jsonc'))) {
        throw 'LuaLS config already exists. See docs/LUALS.md for merging settings.'
    }
    Copy-Item -LiteralPath $editorConfig -Destination (Join-Path $folder '.luarc.json') -ErrorAction Stop
    Write-Output "Open $folder as a workspace in your LuaLS editor."
    return
}

if ($Action -eq 'Create') {
    $template = Join-Path $game 'docs/examples/modding/lab_block'
    $target = Join-Path $mods $ModId
    if ((Test-Path -LiteralPath $target) -or (Test-Path -LiteralPath "$target.zip")) {
        throw "A mod with this name already exists: $ModId"
    }
    $files = @('manifest.json','client/main.lua','server/prefabs.json')
    $sources = @{}
    foreach ($name in $files) {
        $sources[$name] = [IO.File]::ReadAllText((Join-Path $template $name),$utf8).Replace('lab_block',$ModId)
    }
    $stage = Join-Path $game ('.new-mod-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path (Join-Path $stage 'client'),(Join-Path $stage 'server'),$mods -Force | Out-Null
    foreach ($name in $files) {
        [IO.File]::WriteAllText((Join-Path $stage $name),$sources[$name],$utf8)
    }
    Copy-Item -LiteralPath $editorConfig -Destination (Join-Path $stage '.luarc.json') -ErrorAction Stop
    [IO.Directory]::Move($stage,$target)
    Write-Output "Created $target"
    Write-Output "Use Test Mod.cmd with ID '$ModId'. Press G in the test room."
    return
}

$runtime = if ($Backend -eq 'vk') { Join-Path $game 'renderers/vulkan' } else { $game }
$exe = Join-Path $runtime 'NoContent.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Renderer is missing: $exe" }
$profile = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'NoContent-ModLab'
$id = 'test_' + [guid]::NewGuid().ToString('N')
$data = Join-Path $profile $id
$session = Join-Path $data "sessions/$id"
New-Item -ItemType Directory -Path $session | Out-Null
$settings = @{
    version=1; volume=65; sensitivity=1; backend=$Backend; language='en'
    width=1280; height=720; fullscreen=$false; vsync=$true; world_gi=0; taa=$true
}
$record = @{
    version=1; id=$id; name="Test mod - $ModId"; world_type='standard'; mods=@($ModId)
    room=@{x=16; y=5; z=16; ceiling=$true}; autosave_minutes=5
    updated=(Get-Date -Format 'yyyy-MM-dd HH:mm'); has_snapshot=$false
    player=@{position=@(0,0.95,2.4); yaw=0; pitch=0; crouched=$false}; entities=@()
}
[IO.File]::WriteAllText((Join-Path $data 'settings.json'),($settings | ConvertTo-Json),$utf8)
[IO.File]::WriteAllText((Join-Path $session 'session.json'),($record | ConvertTo-Json -Depth 6),$utf8)
Write-Output "Test data and logs: $data"
$arguments = @('--session',$id,'--dev-lua-reload')
if ($Check) { $arguments += @('--session-smoke','--session-smoke-frames','140','--graphics-capture','--preview-key','G') }
$oldData = $env:NC_USERDATA
try {
    $env:NC_USERDATA = $data
    $window = if ($Check) { 'Hidden' } else { 'Normal' }
    $process = Start-Process -FilePath $exe -WorkingDirectory $runtime -ArgumentList $arguments -WindowStyle $window -PassThru
    if ($Check) {
        if (!$process.WaitForExit(30000)) {
            Stop-Process -InputObject $process
            throw "Test timed out. Logs: $data"
        }
        $saved = Get-Content -LiteralPath (Join-Path $session 'session.json') -Raw | ConvertFrom-Json
        $errors = Get-Content -LiteralPath (Join-Path $data 'logs/nocontent-errors.log') -Raw
        if ($process.ExitCode -ne 0 -or !$saved.has_snapshot -or $errors -match '\[ERROR\]') {
            throw "Test failed. Logs: $data"
        }
    }
} finally {
    $env:NC_USERDATA = $oldData
}
