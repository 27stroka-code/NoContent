param(
    [string]$Destination='C:\NoContent-Portable\NoContent',
    [string]$ScenarioCompiler,
    [string]$Engine = 'C:\NoContent-deps\doriax-0.8.5\engine'
)
$ErrorActionPreference='Stop'
$projectDir=Split-Path $PSScriptRoot -Parent
$sharedBuildRoot=Join-Path (Split-Path $projectDir -Parent) 'NoContent-build'
$buildRoot=Join-Path $sharedBuildRoot 'doriax085'
$destinationDir=[IO.Path]::GetFullPath($Destination)
if(Test-Path -LiteralPath $destinationDir){throw "Destination already exists; choose a new empty destination: $destinationDir"}
foreach($backend in @('gl','vk')){if(!(Test-Path -LiteralPath "$buildRoot\$backend\Release\NoContent.exe")){throw "Build $backend Release first."}}
New-Item -ItemType Directory -Path "$destinationDir\renderers\vulkan","$destinationDir\tools","$destinationDir\licenses" -Force | Out-Null
Copy-Item -LiteralPath "$buildRoot\gl\Release\NoContent.exe" -Destination "$destinationDir\NoContent.exe"
Copy-Item -LiteralPath "$buildRoot\vk\Release\NoContent.exe" -Destination "$destinationDir\renderers\vulkan\NoContent.exe"
Copy-Item -LiteralPath "$buildRoot\gl\Release\NoContentDiagnostics.exe","$projectDir\NoContent_Debug.cmd","$projectDir\Open Logs.cmd" -Destination $destinationDir
$translation = Join-Path $sharedBuildRoot 'localization/runtime'
if (Test-Path -LiteralPath (Join-Path $translation 'worker.py') -PathType Leaf) {
    Copy-Item -LiteralPath $translation -Destination (Join-Path $destinationDir 'localization') -Recurse
}
foreach($directory in @('assets','mods','lua')){Copy-Item -LiteralPath "$projectDir\$directory" -Destination $destinationDir -Recurse}
# Historical texture variants/prompts are not used by the game.
foreach($relative in @('assets\textures\concrete-original.png','assets\textures\concrete-toon.png','assets\textures\concrete-uniform-prompt.txt','assets\shaders\world-gi\sample.glsl')){
    $file=[IO.Path]::GetFullPath((Join-Path $destinationDir $relative))
    if(!$file.StartsWith($destinationDir+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid package path'}
    if(Test-Path -LiteralPath $file){Remove-Item -LiteralPath $file}
}
Set-Content -LiteralPath "$destinationDir\nocontent.portable" -Value 'NoContent portable layout v1: shared assets/mods, OpenGL root, Vulkan renderers/vulkan.' -Encoding UTF8
$scenarioDestination = Join-Path $destinationDir 'tools/scenario'
New-Item -ItemType Directory -Path $scenarioDestination | Out-Null
Copy-Item -LiteralPath "$projectDir/tools/scenario/nc_scenario.h" -Destination $scenarioDestination
Copy-Item -LiteralPath "$projectDir/tools/scenario/examples" -Destination $scenarioDestination -Recurse
if ($ScenarioCompiler) {
    $compilerDir = Get-Item -LiteralPath $ScenarioCompiler
    foreach ($component in @('zig.exe','lib','LICENSE')){
        if (!(Test-Path -LiteralPath (Join-Path $compilerDir.FullName $component))) {
            throw "Scenario compiler is missing $component"
        }
    }
    $zigDestination = Join-Path $scenarioDestination 'zig'
    New-Item -ItemType Directory -Path $zigDestination | Out-Null
    foreach ($component in @('zig.exe','lib','LICENSE')){
        Copy-Item -LiteralPath (Join-Path $compilerDir.FullName $component) -Destination $zigDestination -Recurse
    }
}
Copy-Item -LiteralPath "$projectDir\tools\portable-check.ps1" -Destination "$destinationDir\tools\Check.ps1"
foreach($physicsExamTool in @('Start-PhysicsExam.ps1','physics-exam-session.json')){Copy-Item -LiteralPath "$projectDir\tools\$physicsExamTool" -Destination "$destinationDir\tools\$physicsExamTool"}
Copy-Item -LiteralPath "$projectDir\Запустить полигон физики.cmd" -Destination "$destinationDir\Запустить полигон физики.cmd"
foreach($sheetTool in @('Start-PhysicsSheetLab.ps1','physics-sheet-session.json')){
    Copy-Item -LiteralPath "$projectDir\tools\$sheetTool" -Destination "$destinationDir\tools\$sheetTool"
}
foreach($variant in @(@{Name='OpenGL';Id='gl'},@{Name='Vulkan';Id='vk'})){
    $sheetCommand='powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\Start-PhysicsSheetLab.ps1" -Backend '+$variant.Id
    Set-Content -LiteralPath "$destinationDir\Cardboard Lab $($variant.Name).cmd" -Encoding ASCII -Value '@echo off',$sheetCommand,'exit /b %errorlevel%'
}
Copy-Item -LiteralPath "$projectDir\third_party\clipper2-2.0.1\LICENSE" -Destination "$destinationDir\licenses\Clipper2-LICENSE.txt"
foreach($document in @('SANDBOX.md','MOD_MANAGER.md','LUA_SECURITY.md','GAMEPLAY_EXTENSIONS.md','PRESENTATION_API.md','ROOM_LIGHTING.md','WORLD_GI.md','GI_RT.md','TAA.md','WORKSPACE_API.md','WORKSPACE_STATUS.md','TERMINAL.md','TERMINAL_STATUS.md','WORLD_EXTENSION_API.md','STOOLCHAIR.md','STOOLCHAIR_STATUS.md')){Copy-Item -LiteralPath "$projectDir\docs\$document" -Destination "$destinationDir\tools\$document"}
New-Item -ItemType Directory -Path "$destinationDir\docs" -Force | Out-Null
Copy-Item -LiteralPath "$projectDir\docs\PHYSICS_EXAM.md" -Destination "$destinationDir\docs\PHYSICS_EXAM.md"
Copy-Item -LiteralPath "$projectDir\docs\DIAGNOSTICS.md" -Destination "$destinationDir\docs\DIAGNOSTICS.md"
foreach($document in @('PHYSICS_LIB.md','PHYSICS_MODELS.md','PHYSICS_MODEL_AUTHORING.md','PHYSICS_SHEET_CUT.md')){Copy-Item -LiteralPath "$projectDir\docs\$document" -Destination "$destinationDir\docs\$document"}
New-Item -ItemType Directory -Path "$destinationDir\docs\evidence\physics-lib" -Force | Out-Null
Copy-Item -LiteralPath "$projectDir\docs\evidence\physics-lib\VALIDATION.md" -Destination "$destinationDir\docs\evidence\physics-lib\VALIDATION.md"
foreach($document in @('WORLD_EXTENSION_API.md','STOOLCHAIR.md','STOOLCHAIR_STATUS.md','stoolchair-preview.png')){Copy-Item -LiteralPath "$projectDir\docs\$document" -Destination "$destinationDir\docs\$document"}
Set-Content -LiteralPath "$destinationDir\Проверить игру.cmd" -Encoding ASCII -Value '@powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\Check.ps1"','@pause'
Copy-Item -LiteralPath "$projectDir\Открыть сохранения.cmd" -Destination $destinationDir
$wamrLicense = Join-Path $buildRoot 'gl/Release/nc-scenario-LICENSE.txt'
if (Test-Path -LiteralPath $wamrLicense) {
    Copy-Item -LiteralPath $wamrLicense -Destination "$destinationDir/licenses/wasm-micro-runtime-LICENSE.txt"
}
$engineLibraries=Join-Path $Engine 'libs'
foreach($library in @('joltphysics','soloud','sokol','sheenbidi','box2d','harfbuzz','tinyxml2','luabridge3','tinygltf','meshoptimizer','nanosvg')){
    foreach($name in @('LICENSE','LICENSE.txt','COPYING')){ $notice=Join-Path "$engineLibraries\$library" $name;if(Test-Path -LiteralPath $notice){Copy-Item -LiteralPath $notice -Destination "$destinationDir\licenses\$library-$name"}}
}
Copy-Item -LiteralPath "$projectDir\ПРОЧИТАЙ МЕНЯ.txt" -Destination $destinationDir
# Keep the modder guide's local references beside it in the package.
$moddingDocs = @(
    'MODDING_GUIDE.md','WORKSPACE_GUIDE.md','MOD_CONTRACT.md','MOD_MANAGER.md','SESSIONS.md',
    'BLENDER_IMPORT.md','CAMERA_AND_AVATAR_API_V0.md','GAMEPLAY_EXTENSIONS.md','LIGHTING_API_V0.md','LUA_SECURITY.md',
    'MATERIALS_LIB.md','PHYSICS_ACCEPTANCE.md','PHYSICS_VISUAL_API.md','PRESENTATION_API.md',
    'SHADER_SDK_V0.md','TERMINAL.md','WORKSPACE_API.md'
)
foreach($guide in $moddingDocs){Copy-Item -LiteralPath "$projectDir\docs\$guide" -Destination "$destinationDir\docs"}
& (Join-Path $PSScriptRoot 'Install-ModdingKit.ps1') -Destination $destinationDir
$files=Get-ChildItem -LiteralPath $destinationDir -File -Recurse
$manifest=foreach($file in $files){[pscustomobject]@{Path=$file.FullName.Substring($destinationDir.Length+1);Bytes=$file.Length;SHA256=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash}}
$manifest | Export-Csv -LiteralPath "$destinationDir\tools\package-manifest.csv" -NoTypeInformation -Encoding UTF8
$total=(Get-ChildItem -LiteralPath $destinationDir -File -Recurse | Measure-Object Length -Sum).Sum
Write-Output ("Created {0}: {1} bytes, {2:N2} MiB" -f $destinationDir,$total,($total/1MB))
