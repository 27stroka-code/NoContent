# Keep Doriax's SSR geometry and compositing path. NoContent controls residency
# and ray resolution independently of the meshes' pipeline creation.
function(nc_reflection_replace anchor replacement)
    string(FIND "${nc_render}" "${anchor}" found)
    if(found LESS 0)
        message(FATAL_ERROR "Review Doriax reflection overlay: ${anchor}")
    endif()
    string(REPLACE "${anchor}" "${replacement}" nc_render "${nc_render}")
    set(nc_render "${nc_render}" PARENT_SCOPE)
endfunction()

if(nc_doriax_085)
    nc_reflection_replace(
        "    bool redirect = false;\n\n    if (!Engine::getFramebuffer()"
        "    bool redirect = false;\n    const bool reflectionActive = nc::reflections::enabled(scene);\n    if (!reflectionActive && ssrWidth) destroySSR();\n\n    if (!Engine::getFramebuffer()")
    nc_reflection_replace(
        "        if (scene->isSSREnabled()){\n            loadSSR();"
        "        if (reflectionActive && scene->isSSREnabled()){\n            loadSSR();")
    nc_reflection_replace(
        "            mesh.submeshes[i].gbufferShader = ShaderPool::get(ShaderType::GBUFFER, mesh.submeshes[i].gbufferShaderProperties, mesh.submeshes[i].customGBufferShaderId);"
        "            mesh.submeshes[i].gbufferShader.reset();\n            if (mesh.submeshes[i].customGBufferShaderId || ncReflectionGBufferAvailable(mesh.submeshes[i].gbufferShaderProperties)){\n            mesh.submeshes[i].gbufferShader = ShaderPool::get(ShaderType::GBUFFER, mesh.submeshes[i].gbufferShaderProperties, mesh.submeshes[i].customGBufferShaderId);")
    nc_reflection_replace(
        "                    return false;\n            }\n        }\n        if (!mesh.submeshes[i].shader->isCreated()){"
        "                    mesh.submeshes[i].gbufferShader.reset();\n            }\n            }\n        }\n        if (!mesh.submeshes[i].shader->isCreated()){")
else()
nc_reflection_replace(
    "    bool redirect = false;\n\n    if (scene->isSSREnabled() && !Engine::getFramebuffer()"
    "    bool redirect = false;\n    const bool reflectionActive = nc::reflections::enabled(scene);\n    if (!reflectionActive && ssrWidth) destroySSR();\n\n    if (reflectionActive && scene->isSSREnabled() && !Engine::getFramebuffer()")
nc_reflection_replace(
    "            mesh.submeshes[i].gbufferShader = ShaderPool::get(ShaderType::GBUFFER, mesh.submeshes[i].gbufferShaderProperties);\n            if (!mesh.submeshes[i].gbufferShader->isCreated())\n                return false;"
    "            mesh.submeshes[i].gbufferShader.reset();\n            if (ncReflectionGBufferAvailable(mesh.submeshes[i].gbufferShaderProperties)){\n                mesh.submeshes[i].gbufferShader = ShaderPool::get(ShaderType::GBUFFER, mesh.submeshes[i].gbufferShaderProperties);\n                if (!mesh.submeshes[i].gbufferShader->isCreated()) mesh.submeshes[i].gbufferShader.reset();\n            }")
endif()
nc_reflection_replace(
    "if (isMainCamera && scene->isSSREnabled() && (Engine::getFramebuffer()"
    "if (isMainCamera && nc::reflections::enabled(scene) && scene->isSSREnabled() && (Engine::getFramebuffer()")
nc_reflection_replace(
    "    // reflection color + mask\n    ssrFramebuffer.setWidth(width);\n    ssrFramebuffer.setHeight(height);"
    "    const unsigned divisor = nc::reflections::divisor(scene);\n    const unsigned rayWidth = (width + divisor - 1) / divisor;\n    const unsigned rayHeight = (height + divisor - 1) / divisor;\n    ssrFramebuffer.setWidth(rayWidth);\n    ssrFramebuffer.setHeight(rayHeight);")
nc_reflection_replace(
    "    ssrBlurFramebuffer.setWidth(width);\n    ssrBlurFramebuffer.setHeight(height);"
    "    ssrBlurFramebuffer.setWidth(rayWidth);\n    ssrBlurFramebuffer.setHeight(rayHeight);")
nc_reflection_replace(
    "    ssrWidth = width;\n    ssrHeight = height;"
    "    ssrWidth = width;\n    ssrHeight = height;\n    std::cout << \"[REFLECTIONS] screen=\" << width << 'x' << height << \" rays=\" << rayWidth << 'x' << rayHeight << \" steps=\" << scene->getSSRMaxSteps() << '\\n';")
if(NOT nc_doriax_085)
nc_reflection_replace(
    "    if (sceneColorFramebuffer.isCreated() && ssrWidth == width && ssrHeight == height)"
    "    if (sceneColorFramebuffer.isCreated() && ssrFramebuffer.isCreated() && ssrBlurFramebuffer.isCreated() && ssrWidth == width && ssrHeight == height)")
endif()

set(nc_render "#include \"${NC_ROOT}/src/doriax/ReflectionBridge.h\"\n#include <filesystem>\n#include <iostream>\n#include \"io/FileData.h\"\n#include \"pool/ShaderPool.h\"\n
static bool ncReflectionGBufferAvailable(unsigned properties){
#if defined(SOKOL_GLCORE) || defined(SOKOL_VULKAN)
#ifdef SOKOL_VULKAN
    constexpr const char* suffix = \"_spirv10.sdat\";
#else
    constexpr const char* suffix = \"_glsl410.sdat\";
#endif
    std::error_code error;
    const auto name = doriax::ShaderPool::getShaderStr(doriax::ShaderType::GBUFFER, properties);
    return std::filesystem::is_regular_file(doriax::FileData::getSystemPath(\"shader://\" + name + suffix), error);
#else
    return true;
#endif
}
\n${nc_render}")
