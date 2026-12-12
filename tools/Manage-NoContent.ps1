param(
    [ValidateSet('Play','Update')][string]$Action = 'Play',
    [string]$ProjectRoot = 'C:\NoContent',
    [string]$BuildRoot = 'C:\NoContent-build',
    [string]$Engine = 'C:\NoContent-deps\doriax-0.8.5\engine'
)
$ErrorActionPreference = 'Stop'
$parent = [IO.Path]::GetFullPath($PSScriptRoot)
$game = Join-Path $parent 'NoContent'
$localData = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'NoContent-Clean'
$marker = 'NoContent clean runtime v1'
$mutex = [Threading.Mutex]::new($false, 'Local\NoContentCleanRuntime')

function Assert-CleanTarget {
    if (!(Test-Path -LiteralPath $game)) { return }
    $directory = Get-Item -LiteralPath $game -Force
    $manifest = Join-Path $game 'nocontent.portable'
    if (!$directory.PSIsContainer -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        !(Test-Path -LiteralPath $manifest -PathType Leaf) -or
        (Get-Content -LiteralPath $manifest -Raw).Trim() -ne $marker) {
        throw "Existing folder is not managed by this updater: $game"
    }
}

function Remove-StagingDirectory([string]$Path) {
    if (!(Test-Path -LiteralPath $Path)) { return }
    $item = Get-Item -LiteralPath $Path -Force
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $item.Parent.FullName -ne $parent -or $item.Name -notmatch '^\.nocontent-(new|old)-[a-f0-9]{32}$') {
        throw "Refusing to remove an unmanaged directory: $Path"
    }
    Remove-Item -LiteralPath $item.FullName -Recurse -Force
}

$locked = $false
try {
    try { $locked = $mutex.WaitOne(0) }
    catch [Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) { throw 'Another clean NoContent action is in progress.' }
    Assert-CleanTarget

    if ($Action -eq 'Play') {
        $exe = Join-Path $game 'NoContent.exe'
        if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Update the clean copy first.' }
        $previousData = $env:NC_USERDATA
        try {
            $env:NC_USERDATA = $localData
            Start-Process -FilePath $exe -WorkingDirectory $game
        } finally {
            $env:NC_USERDATA = $previousData
        }
        return
    }

    $running = Get-Process NoContent -ErrorAction SilentlyContinue | Where-Object {
        $_.Path -and $_.Path.StartsWith($game + '\', [StringComparison]::OrdinalIgnoreCase)
    }
    if ($running) { throw 'Close the clean copy of NoContent before updating it.' }

    $releaseBuildRoot = Join-Path $BuildRoot 'doriax085'
    $executables = @{
        'NoContent.exe' = Join-Path $releaseBuildRoot 'gl\Release\NoContent.exe'
        'renderers\vulkan\NoContent.exe' = Join-Path $releaseBuildRoot 'vk\Release\NoContent.exe'
        'NoContentDiagnostics.exe' = Join-Path $releaseBuildRoot 'gl\Release\NoContentDiagnostics.exe'
    }
    foreach ($file in $executables.Values) {
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing Release build: $file" }
    }
    $assets = Join-Path $ProjectRoot 'assets'
    if (!(Test-Path -LiteralPath (Join-Path $assets 'shaders') -PathType Container)) {
        throw "Missing game assets: $assets"
    }

    $id = [guid]::NewGuid().ToString('N')
    $stage = Join-Path $parent ".nocontent-new-$id"
    $old = Join-Path $parent ".nocontent-old-$id"
    $currentMods = Join-Path $game 'mods'
    $stagedMods = Join-Path $stage 'mods'
    $previousMods = Join-Path $old 'mods'
    $keepMods = Test-Path -LiteralPath $currentMods
    if ($keepMods -and !(Test-Path -LiteralPath $currentMods -PathType Container)) {
        throw "Expected a mods directory: $currentMods"
    }
    $modsMoved = $false
    New-Item -ItemType Directory -Path $stage | Out-Null
    try {
        New-Item -ItemType Directory -Path (Join-Path $stage 'renderers\vulkan'),
            (Join-Path $stage 'licenses') | Out-Null
        if (!$keepMods) { New-Item -ItemType Directory -Path $stagedMods | Out-Null }
        foreach ($relative in $executables.Keys) {
            $target = Join-Path $stage $relative
            Copy-Item -LiteralPath $executables[$relative] -Destination $target
            if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $executables[$relative]).Hash) {
                throw "Release build changed during copy: $relative"
            }
        }
        Copy-Item -LiteralPath $assets -Destination $stage -Recurse
        Copy-Item -LiteralPath (Join-Path $ProjectRoot 'NoContent_Debug.cmd'),(Join-Path $ProjectRoot 'Open Logs.cmd') -Destination $stage
        New-Item -ItemType Directory -Path (Join-Path $stage 'docs') | Out-Null
        Copy-Item -LiteralPath (Join-Path $ProjectRoot 'docs/DIAGNOSTICS.md') -Destination (Join-Path $stage 'docs')
        & (Join-Path $ProjectRoot 'tools/Install-ModdingKit.ps1') -Destination $stage
        $savedLogs = Get-Item -LiteralPath (Join-Path $game 'logs') -ErrorAction SilentlyContinue
        if ($savedLogs -and $savedLogs.PSIsContainer -and !($savedLogs.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            Copy-Item -LiteralPath $savedLogs.FullName -Destination (Join-Path $stage 'logs') -Recurse
        }
        $translation = Join-Path $BuildRoot 'localization/runtime'
        if (Test-Path -LiteralPath (Join-Path $translation 'worker.py') -PathType Leaf) {
            Copy-Item -LiteralPath $translation -Destination (Join-Path $stage 'localization') -Recurse
        }
        foreach ($relative in @('textures\concrete-original.png','textures\concrete-toon.png',
                                'textures\concrete-uniform-prompt.txt','shaders\world-gi\sample.glsl')) {
            $historical = Join-Path (Join-Path $stage 'assets') $relative
            if (Test-Path -LiteralPath $historical -PathType Leaf) { Remove-Item -LiteralPath $historical }
        }

        $licenseDir = Join-Path $stage 'licenses'
        foreach ($library in @('joltphysics','soloud','sokol','sheenbidi','box2d','harfbuzz','tinyxml2','luabridge3','tinygltf','meshoptimizer','nanosvg')) {
            foreach ($name in @('LICENSE','LICENSE.txt','COPYING')) {
                $notice = Join-Path $Engine "libs\$library\$name"
                if (Test-Path -LiteralPath $notice -PathType Leaf) {
                    Copy-Item -LiteralPath $notice -Destination (Join-Path $licenseDir "$library-$name")
                }
            }
        }
        $clipper = Join-Path $ProjectRoot 'third_party\clipper2-2.0.1\LICENSE'
        if (Test-Path -LiteralPath $clipper -PathType Leaf) {
            Copy-Item -LiteralPath $clipper -Destination (Join-Path $licenseDir 'Clipper2-LICENSE.txt')
        }
        $wasm = Join-Path $releaseBuildRoot 'gl\Release\nc-scenario-LICENSE.txt'
        if (Test-Path -LiteralPath $wasm -PathType Leaf) {
            Copy-Item -LiteralPath $wasm -Destination (Join-Path $licenseDir 'wasm-micro-runtime-LICENSE.txt')
        }
        Set-Content -LiteralPath (Join-Path $stage 'nocontent.portable') -Value $marker -Encoding Ascii

        if (Test-Path -LiteralPath $game) { [IO.Directory]::Move($game, $old) }
        try {
            if ($keepMods) {
                [IO.Directory]::Move($previousMods, $stagedMods)
                $modsMoved = $true
            }
            [IO.Directory]::Move($stage, $game)
            $modsMoved = $false
        }
        catch {
            if ($modsMoved) {
                Write-Warning "Restoring your mods from $stagedMods"
                [IO.Directory]::Move($stagedMods, $previousMods)
                $modsMoved = $false
            }
            if (Test-Path -LiteralPath $old) { [IO.Directory]::Move($old, $game) }
            throw
        }
        if (Test-Path -LiteralPath $old) { Write-Host "Previous runtime: $old" }
        Write-Host "Updated: $game"
    } finally {
        if (!$modsMoved) { Remove-StagingDirectory $stage }
    }
} finally {
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
