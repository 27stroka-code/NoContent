param([Parameter(Mandatory)][string]$Destination,[switch]$KeepExistingDocs)
$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot -Parent
$docs = Join-Path $Destination 'docs'
$tools = Join-Path $Destination 'tools'
$examples = Join-Path $docs 'examples/modding'
New-Item -ItemType Directory -Path $docs,$tools,$examples -Force | Out-Null
foreach ($name in @('Create Mod.cmd','Test Mod.cmd','Setup LuaLS.cmd','MODDING_START.md')) {
    Copy-Item -LiteralPath (Join-Path $project $name) -Destination $Destination
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'ModdingKit.ps1') -Destination $tools
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'lua-ls') -Destination $tools -Recurse -Force
foreach ($name in @('MODDING_QUICK_START.md','LUALS.md','MOD_CONTRACT.md','BLENDER_IMPORT.md','WORKSPACE_GUIDE.md',
                    'WORKSPACE_API.md','DIAGNOSTICS.md','LIGHTING_API_V0.md','MATERIALS_LIB.md','MOD_MANAGER.md')) {
    if (!$KeepExistingDocs -or $name -eq 'MODDING_QUICK_START.md' -or
        !(Test-Path -LiteralPath (Join-Path $docs $name))) {
        Copy-Item -LiteralPath (Join-Path $project "docs/$name") -Destination $docs
    }
}
foreach ($entry in Get-ChildItem -LiteralPath (Join-Path $project 'docs/examples/modding')) {
    if (!$KeepExistingDocs -or !(Test-Path -LiteralPath (Join-Path $examples $entry.Name))) {
        Copy-Item -LiteralPath $entry.FullName -Destination $examples -Recurse -Force
    }
}
