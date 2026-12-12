param(
    [string]$Root = (Split-Path $PSScriptRoot -Parent),
    [ValidateSet('gl','vk')][string]$Backend = 'gl'
)
$ErrorActionPreference = 'Stop'
$rootPath = [IO.Path]::GetFullPath($Root)
$exe = if ($Backend -eq 'vk') { Join-Path $rootPath 'renderers/vulkan/NoContent.exe' } else { Join-Path $rootPath 'NoContent.exe' }
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "NoContent executable not found: $exe" }
$userData = Join-Path $rootPath "userdata-structural-lab/$Backend"
$session = Join-Path $userData 'sessions/structural'
New-Item -ItemType Directory -Path $session -Force | Out-Null
if (!(Test-Path -LiteralPath "$session/session.json")) {
    Copy-Item -LiteralPath "$PSScriptRoot/physics-structural-session.json" -Destination "$session/session.json"
}
$settings = Join-Path $userData 'settings.json'
if (!(Test-Path -LiteralPath $settings)) {
    @{version=1; volume=50; sensitivity=1; backend=$Backend; language='ru'; width=1280; height=720;
      fullscreen=$false; vsync=$true; taa=$true; world_gi=0} |
        ConvertTo-Json | Set-Content -LiteralPath $settings -Encoding UTF8
}
$originalUserData = $env:NC_USERDATA
try {
    $env:NC_USERDATA = $userData
    Start-Process -FilePath $exe -WorkingDirectory $rootPath -ArgumentList @('--session','structural') -WindowStyle Normal
} finally {
    $env:NC_USERDATA = $originalUserData
}
