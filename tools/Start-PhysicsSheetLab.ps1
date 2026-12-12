param(
    [string]$Root = (Split-Path $PSScriptRoot -Parent),
    [ValidateSet('gl','vk')][string]$Backend = 'gl'
)
$ErrorActionPreference = 'Stop'
$game = [IO.Path]::GetFullPath($Root)
$exe = if ($Backend -eq 'vk') { Join-Path $game 'renderers/vulkan/NoContent.exe' }
       else { Join-Path $game 'NoContent.exe' }
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "NoContent executable not found: $exe" }
$data = Join-Path $game "userdata-physics-sheet/$Backend"
$session = Join-Path $data 'sessions/sheet'
New-Item -ItemType Directory -Path $session -Force | Out-Null
if (!(Test-Path -LiteralPath "$session/session.json")) {
    Copy-Item -LiteralPath "$PSScriptRoot/physics-sheet-session.json" -Destination "$session/session.json"
}
if (!(Test-Path -LiteralPath "$data/settings.json")) {
    @{version=1; volume=50; sensitivity=1; backend=$Backend; language='ru'; width=1280; height=720;
      fullscreen=$false; vsync=$true; taa=$true; world_gi=0} |
        ConvertTo-Json | Set-Content -LiteralPath "$data/settings.json" -Encoding UTF8
}
$original = $env:NC_USERDATA
try {
    $env:NC_USERDATA = $data
    Start-Process -FilePath $exe -WorkingDirectory $game -ArgumentList @('--session','sheet')
} finally {
    $env:NC_USERDATA = $original
}
