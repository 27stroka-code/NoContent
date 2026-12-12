param(
    [Parameter(Mandatory=$true)][string]$MinecraftDirectory,
    [switch]$ServerAddon,
    [switch]$AttachOnly,
    [ValidateSet('NeoForge1211','Forge1201')][string]$Runtime = 'NeoForge1211',
    [switch]$PackAddon,
    [string]$Launcher,
    [string]$Instance = 'winterF-NoContent',
    [string]$NoContentData = (Join-Path $env:LOCALAPPDATA 'NoContent')
)
$ErrorActionPreference='Stop'
if($ServerAddon -and $Launcher){throw 'Launcher configuration applies to the client, not a server addon.'}
if($AttachOnly -and ($ServerAddon -or $Launcher)){throw 'AttachOnly selects an existing client profile without starting a launcher.'}
$game=(Resolve-Path -LiteralPath $MinecraftDirectory).Path
if($Runtime -eq 'Forge1201'){
    $additional=Join-Path $game 'TLauncherAdditional.json'
    if(Test-Path -LiteralPath $additional){
        $metadata=Get-Content -LiteralPath $additional -Raw | ConvertFrom-Json
        $selected=$metadata.modpack.version.minecraftVersionName.name
        if($selected -and $selected -ne '47.4.28'){
            throw "TLauncher selects Forge $selected. Open this mod-pack's settings, choose Forge 47.4.28 and save before installing the bridge. Editing only the version JSON does not update the launcher's selection."
        }
    }
}
$kind=if($ServerAddon){'companion'}else{'client'}
$prefix=if($Runtime -eq 'Forge1201'){'nocontent-bridge-forge1201'}else{'nocontent-bridge'}
$project=if($Runtime -eq 'Forge1201'){'minecraft-forge1201'}else{'minecraft'}
$kit=if($Runtime -eq 'Forge1201'){'forge1201/'}else{''}
if($PackAddon -and $Runtime -ne 'Forge1201'){throw 'The archive addon belongs to the Forge1201 runtime.'}
$jar=Join-Path $PSScriptRoot "$kit$kind/$prefix-$kind-0.1.0.jar"
if(!(Test-Path -LiteralPath $jar)){
    $jar=Join-Path $PSScriptRoot "../../integrations/$project/$kind/build/libs/$prefix-$kind-0.1.0.jar"
}
if(!(Test-Path -LiteralPath $jar)){throw 'Bridge JAR is missing. Build or unpack the complete bridge kit.'}
$mods=Join-Path $game 'mods';New-Item -ItemType Directory -Path $mods -Force | Out-Null
$target=Join-Path $mods (Split-Path $jar -Leaf)
if((Test-Path -LiteralPath $target) -and (Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $jar).Hash){
    $backup=Join-Path $game ('nocontent-backups/'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Path $backup -Force | Out-Null
    Copy-Item -LiteralPath $target -Destination $backup
    # Never truncate a JAR that a running Java process may still have open.
    $staged=$target+'.installing'
    Copy-Item -LiteralPath $jar -Destination $staged -Force
    try {Move-Item -LiteralPath $target -Destination (Join-Path $backup ('loaded-'+(Split-Path $target -Leaf)))}
    catch {Remove-Item -LiteralPath $staged;throw 'Close Minecraft and run the installer again: the existing bridge JAR is locked.'}
    Move-Item -LiteralPath $staged -Destination $target
}
if(!(Test-Path -LiteralPath $target) -or (Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $jar).Hash){Copy-Item -LiteralPath $jar -Destination $target -Force}
if($PackAddon){
    foreach($module in @('companion','packcompat')){
        $extra=Join-Path $PSScriptRoot "forge1201/$module/$prefix-$module-0.1.0.jar"
        if(!(Test-Path -LiteralPath $extra)){$extra=Join-Path $PSScriptRoot "../../integrations/$project/$module/build/libs/$prefix-$module-0.1.0.jar"}
        if(!(Test-Path -LiteralPath $extra)){throw "Missing $module JAR in bridge kit."}
        $destination=Join-Path $mods (Split-Path $extra -Leaf)
        if(Test-Path -LiteralPath $destination){
            if((Get-FileHash -LiteralPath $destination).Hash -eq (Get-FileHash -LiteralPath $extra).Hash){continue}
            $backup=Join-Path $game ('nocontent-backups/'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
            New-Item -ItemType Directory -Path $backup -Force | Out-Null
            Move-Item -LiteralPath $destination -Destination $backup
        }
        Copy-Item -LiteralPath $extra -Destination $destination
    }
}
if($Launcher -or $AttachOnly){
    $configuration=@{schema=1;mode='attach';gameDirectory=$game}
    if($Launcher){
    $exe=(Resolve-Path -LiteralPath $Launcher).Path
    if([IO.Path]::GetFileName($exe).ToLowerInvariant() -notin @('prismlauncher.exe','multimc.exe')){throw 'Use Prism Launcher or MultiMC.'}
    $configuration=@{schema=1;mode='launcher';program=$exe;arguments=@('--dir',(Split-Path $exe -Parent),'--launch',$Instance)}
    }
    if($Runtime -eq 'Forge1201'){$configuration.runtime=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'forge1201/runtime.json') -Raw | ConvertFrom-Json}
    $configDir=Join-Path $NoContentData 'minecraft';New-Item -ItemType Directory -Path $configDir -Force | Out-Null
    $config=Join-Path $configDir 'launcher.json'
    if(Test-Path -LiteralPath $config){Copy-Item -LiteralPath $config -Destination ($config+'.before-install')}
    $configuration | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $config -Encoding utf8
}
if($Runtime -eq 'Forge1201'){Write-Output "Installed $kind adapter into $mods. Minecraft 1.20.1, Forge 47.4.28, Java 17."}
else{Write-Output "Installed $kind adapter into $mods. Minecraft 1.21.1, NeoForge 21.1.x (21.1.238+) and Java 21 are required."}
if($AttachOnly){Write-Output "Selected existing Minecraft directory: $game. Start this profile in your launcher, then press F8 in NoContent. Automatic launcher startup is disabled."}
