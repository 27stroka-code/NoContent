param(
    [ValidateSet('configure','build','run','test','shaders')][string]$Action = 'build',
    [ValidateSet('gl','vk')][string]$Backend = 'gl',
    [ValidateSet('Debug','Release')][string]$Config = 'Release',
    [string]$Engine = 'C:\NoContent-deps\doriax-0.8.5\engine',
    [string]$ShaderCompiler = 'C:\NoContent-deps\doriax085-sdk\doriax-editor-cmd.exe',
    [ValidateSet('QUICK','FULL','RELEASE')][string]$Suite = 'FULL'
)
$ErrorActionPreference = 'Stop'
$projectDir = Split-Path $PSScriptRoot -Parent
$buildDir = Join-Path (Split-Path $projectDir -Parent) "NoContent-build\doriax085\$Backend"
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (!$cmake) { $cmake = 'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' }
if (!(Test-Path -LiteralPath $cmake)) { throw 'CMake not found. Use Developer PowerShell for VS 2022.' }
if ($Backend -eq 'vk' -and !$env:VULKAN_SDK) {
    if (Test-Path -LiteralPath 'C:\VulkanSDK\1.4.357.0\Include\vulkan\vulkan.h') {
        $env:VULKAN_SDK = 'C:\VulkanSDK\1.4.357.0'
    } else { throw 'Set VULKAN_SDK to your SDK directory, then configure Vulkan again.' }
}
if ($Action -eq 'shaders') {
    if (!(Test-Path -LiteralPath $ShaderCompiler)) { throw "Doriax 0.8.5 shader compiler not found: $ShaderCompiler" }
    $shaderArgs = @('--cli', $ShaderCompiler, '--output', "$projectDir\assets\shaders")
    if ($env:VULKAN_SDK) { $shaderArgs += @('--sdk', (Join-Path $env:VULKAN_SDK 'Bin')) }
    & python "$projectDir\tools\build_doriax085_shaders.py" @shaderArgs
    if ($LASTEXITCODE) { throw 'Doriax shader generation failed.' }
    $sdkArgs = @('--sdk', 'C:\VulkanSDK\1.4.357.0\Bin')
    if ($env:VULKAN_SDK) { $sdkArgs = @('--sdk', (Join-Path $env:VULKAN_SDK 'Bin')) }
    foreach ($demo in @(@{Mod='chromatic_surface_demo'; Hook='chromatic.glsl'}, @{Mod='parkour'; Hook='soft_matte.glsl'})) {
        & python "$projectDir\tools\shader_sdk.py" --mod "$projectDir\mods\$($demo.Mod)" --source "shaders/$($demo.Hook)" @sdkArgs
        if ($LASTEXITCODE) { throw "Shader generation failed for $($demo.Mod)." }
    }
    exit
}
if ($Action -in 'configure','build') {
    $graphics = if ($Backend -eq 'gl') { 'glcore' } else { 'vulkan' }
    & $cmake -S $Engine -B $buildDir -G 'Visual Studio 17 2022' -A x64 "-DAPP_NAME=NoContent" "-DPROJECT_ROOT=$projectDir" "-DGRAPHIC_BACKEND=$graphics" -DCPP_EXCEPTIONS_ENABLED=ON
    if ($LASTEXITCODE) { throw 'CMake configure failed.' }
}
if ($Action -eq 'build') {
    & $cmake --build $buildDir --config $Config --parallel 4
    if ($LASTEXITCODE) { throw 'Build failed.' }
}
if ($Action -eq 'test') {
    $filter = @()
    if ($Suite -eq 'QUICK') {
        $filter = @('-R', '^nc_(core_contract|mod_isolation|modding_.*|materials_lib|event_contract|session_contract|mod_platform)$')
    }
    & (Join-Path (Split-Path $cmake -Parent) 'ctest.exe') --test-dir $buildDir -C $Config --output-on-failure --no-tests=error @filter
    $failed = $LASTEXITCODE -ne 0
    if ($Suite -ne 'QUICK') {
        $nativeArgs = @($Backend, $Config, '--smoke')
        if ($Suite -eq 'RELEASE') {
            & python "$projectDir\tests\check_modding_guide.py"
            if ($LASTEXITCODE) { $failed = $true }
            $nativeArgs += '--sessions'
        }
        & python "$projectDir\tools\test_modding_native.py" @nativeArgs
        if ($LASTEXITCODE) { $failed = $true }
        if ($Suite -eq 'RELEASE') {
            & python "$projectDir\tools\test_modding_stress.py" $Backend --startup-recovery --config $Config
            if ($LASTEXITCODE) { $failed = $true }
        }
    }
    if ($failed) { throw "$Suite checks failed." }
}
if ($Action -eq 'run') {
    $exe = Join-Path $buildDir "$Config\NoContent.exe"
    if (!(Test-Path -LiteralPath $exe)) { throw "Build $Backend $Config first." }
    & $exe
    if ($LASTEXITCODE) { throw "NoContent exited with code $LASTEXITCODE" }
    $errors = Get-Content -LiteralPath (Join-Path (Split-Path $exe -Parent) 'launcher-errors.log') -Raw
    if ($errors -match '\[ERROR\]') { throw $errors }
}
