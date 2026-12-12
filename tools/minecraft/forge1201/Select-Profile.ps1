param(
    [string]$MinecraftDirectory = $PSScriptRoot,
    [string]$NoContentData = (Join-Path $env:LOCALAPPDATA 'NoContent')
)
$ErrorActionPreference='Stop'
$game=(Resolve-Path -LiteralPath $MinecraftDirectory).Path
$policy=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'runtime.json') -Raw | ConvertFrom-Json
$additional=Join-Path $game 'TLauncherAdditional.json'
if(Test-Path -LiteralPath $additional){
    $metadata=Get-Content -LiteralPath $additional -Raw | ConvertFrom-Json
    $selected=$metadata.modpack.version.minecraftVersionName.name
    if($selected -and $selected -ne $policy.loaderVersion){throw "TLauncher selects Forge $selected. Choose Forge $($policy.loaderVersion) in this mod-pack's settings and save first."}
}
if(!(Test-Path -LiteralPath (Join-Path $game ('mods/'+$policy.clientJar)))){throw 'Select the prepared Minecraft profile directory containing the Forge bridge client.'}
$dir=Join-Path $NoContentData 'minecraft';New-Item -ItemType Directory -Path $dir -Force | Out-Null
$config=Join-Path $dir 'launcher.json'
if(Test-Path -LiteralPath $config){Copy-Item -LiteralPath $config -Destination ($config+'.before-forge1201-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))}
$document=@{schema=1;mode='attach';gameDirectory=$game;runtime=$policy}
$text=$document | ConvertTo-Json -Depth 5
[IO.File]::WriteAllText($config,$text,[Text.UTF8Encoding]::new($false))
Write-Output "Selected $game. Start this profile with your launcher, then press F8 in NoContent."
