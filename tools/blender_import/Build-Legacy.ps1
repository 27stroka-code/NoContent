param(
    [ValidateSet('gl','vk')][string]$Backend='gl',
    [string]$Engine='C:/Doriax/engine',
    [string]$BuildDirectory,
    [string]$ShaderPack='C:/NoContent-backups/pre-doriax085/source/assets/shaders'
)
$ErrorActionPreference='Stop'
$source=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if(!$BuildDirectory){$BuildDirectory="C:/NoContent-build/$Backend"}
$cmake=(Get-Command cmake -ErrorAction SilentlyContinue).Source
if(!$cmake){$cmake='C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'}
$renderer=Join-Path $Engine 'core/subsystem/RenderSystem.cpp'
if(!(Test-Path -LiteralPath $renderer) -or (Select-String -LiteralPath $renderer -Pattern 'void RenderSystem::renderBlit(TextureRender* source, FramebufferRender* destination' -Quiet)){
    throw 'Pass the local Doriax 0.7.x checkout as -Engine.'
}
if(!(Test-Path -LiteralPath (Join-Path $ShaderPack 'blit_glsl410.sdat')) -or
   !(Test-Path -LiteralPath (Join-Path $ShaderPack 'blit_spirv10.sdat'))){
    throw 'Pass a paired Doriax 0.7.x shader pack as -ShaderPack.'
}
if($Backend -eq 'vk' -and !$env:VULKAN_SDK){$env:VULKAN_SDK='C:/VulkanSDK/1.4.357.0'}
$backendId=if($Backend -eq 'vk'){'vulkan'}else{'glcore'}
& $cmake -S $Engine -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64 -DAPP_NAME=NoContent "-DPROJECT_ROOT=$source" "-DGRAPHIC_BACKEND=$backendId" -DCPP_EXCEPTIONS_ENABLED=ON "-DNC_DORIAX_LEGACY_SHADER_DIR=$ShaderPack"
if($LASTEXITCODE){exit $LASTEXITCODE}
& $cmake --build $BuildDirectory --config Release --target NoContent --parallel 4
exit $LASTEXITCODE
