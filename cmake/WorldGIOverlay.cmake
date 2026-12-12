# Small, guarded build overlay. The installed Doriax checkout stays byte-identical.
set(nc_render_source "${DORIAX_ROOT}/core/subsystem/RenderSystem.cpp")
file(READ "${nc_render_source}" nc_render)
string(FIND "${nc_render}" "void RenderSystem::renderBlit(TextureRender* source, FramebufferRender* destination" nc_new_blit)
set(nc_doriax_085 OFF)
if(NOT nc_new_blit LESS 0)
    set(nc_doriax_085 ON)
endif()
include("${NC_ROOT}/cmake/ReflectionOverlay.cmake")
set(nc_anchor "render.applyUniformBlock(mesh.submeshes[i].slotFSLighting, sizeof(fs_lighting_t), &fs_lighting);")
string(FIND "${nc_render}" "${nc_anchor}" nc_found)
if(nc_found LESS 0)
    message(FATAL_ERROR "Doriax lit-draw contract changed; review the World GI overlay.")
endif()
string(REPLACE "${nc_anchor}" "${nc_anchor}\n                if(nc::gi::bridge::bind) nc::gi::bridge::bind(scene, render, lightingShaderData);\n                nc::surface::bind(scene,mesh.submeshes[i],render,lightingShaderData);" nc_render "${nc_render}")
# Reuse only the engine's geometry pass, independently of SSR/reflections.
string(REPLACE "if (scene->isSSREnabled()){\n            bool gbufferHasBaseColorTex" "if (scene->isSSREnabled() || (nc::gi::bridge::needsGBuffer && nc::gi::bridge::needsGBuffer(scene))){\n            bool gbufferHasBaseColorTex" nc_render "${nc_render}")
string(REPLACE "if (scene->isSSREnabled()){\n            ObjectRender& gbufferRender" "if (mesh.submeshes[i].gbufferShader){\n            ObjectRender& gbufferRender" nc_render "${nc_render}")
set(nc_filter_anchor "        // Screen-space AO is produced once for the main camera before its color pass.")
string(FIND "${nc_render}" "${nc_filter_anchor}" nc_filter_found)
if(nc_filter_found LESS 0)
    message(FATAL_ERROR "Review GI filtering geometry-pass insertion for this Doriax version.")
endif()
set(nc_filter_hook "        if (isMainCamera && nc::gi::bridge::needsGBuffer && nc::gi::bridge::needsGBuffer(scene)){\n            unsigned fw = useFixedRes ? fixedResWidth : (camera.renderToTexture ? camera.framebuffer->getWidth() : (unsigned)Engine::getViewRect().getWidth());\n            unsigned fh = useFixedRes ? fixedResHeight : (camera.renderToTexture ? camera.framebuffer->getHeight() : (unsigned)Engine::getViewRect().getHeight());\n            if (ensureGBufferFramebuffer(fw,fh)){\n                if (!useSSR) renderGBufferPass(camera);\n                if(nc::gi::bridge::prepare) nc::gi::bridge::prepare(scene,camera,gbufferFramebuffer.getRender().getColorAttachmentTexture(0),gbufferFramebuffer.getRender().getColorAttachmentTexture(1),fw,fh);\n            }\n        }\n\n")
string(REPLACE "${nc_filter_anchor}" "${nc_filter_hook}${nc_filter_anchor}" nc_render "${nc_render}")
# Generic optional temporal postprocess callbacks; no renderer-owned policy.
foreach(anchor IN ITEMS "bool RenderSystem::isFixedResolutionActive() const{" "        bool useSSR = false;" "if (hasMultipleCameras || hasReflectionProbes){" "ensureFixedResFramebuffer(scene->getFixedResolutionWidth(),")
 string(FIND "${nc_render}" "${anchor}" position)
 if(position LESS 0)
  message(FATAL_ERROR "Review temporal postprocess overlay: ${anchor}")
 endif()
endforeach()
string(REPLACE "bool RenderSystem::isFixedResolutionActive() const{"
 "bool RenderSystem::isFixedResolutionActive() const{\n    if((nc::temporal::bridge::active && nc::temporal::bridge::active(scene)) || (nc::atmosphere::bridge::active && nc::atmosphere::bridge::active(scene))) return !disableFixedResolution && Engine::getMainScene()==scene;" nc_render "${nc_render}")
string(REPLACE "ensureFixedResFramebuffer(scene->getFixedResolutionWidth(),\n                    scene->getFixedResolutionHeight(), scene->getFixedResolutionFilter())"
 "ensureFixedResFramebuffer(scene->isFixedResolutionEnabled()?scene->getFixedResolutionWidth():unsigned(Engine::getViewRect().getWidth()),\n                    scene->isFixedResolutionEnabled()?scene->getFixedResolutionHeight():unsigned(Engine::getViewRect().getHeight()), scene->getFixedResolutionFilter())" nc_render "${nc_render}")
string(REPLACE "        bool useSSR = false;"
 "        if(useFixedRes && nc::temporal::bridge::jitter) nc::temporal::bridge::jitter(scene,camera,fixedResWidth,fixedResHeight);\n        bool useSSR = false;" nc_render "${nc_render}")
string(REPLACE "if (hasMultipleCameras || hasReflectionProbes){" "if (hasMultipleCameras || hasReflectionProbes || (isMainCamera && nc::temporal::bridge::active && nc::temporal::bridge::active(scene))){" nc_render "${nc_render}")
set(nc_taa_present "        if (useFixedRes){\n            renderFixedResolutionBlit();\n        }")
string(FIND "${nc_render}" "${nc_taa_present}" nc_taa_found)
if(nc_taa_found LESS 0)
 message(FATAL_ERROR "Review temporal-AA presentation overlay contract")
endif()
set(nc_blit_destination "            renderBlit(post,Engine::getViewRect());")
if(nc_doriax_085)
    set(nc_blit_destination "            const Rect viewport=Engine::getViewRect();\n            auto* framebuffer=Engine::getFramebuffer();\n            renderBlit(post,framebuffer?&framebuffer->getRender():nullptr,&viewport);")
endif()
string(REPLACE "${nc_taa_present}"
 "        if (useFixedRes){\n            TextureRender* post=&fixedResFramebuffer.getRender().getColorTexture();\n            auto& postDepth=(useSSR?sceneColorFramebuffer:fixedResFramebuffer).getRender().getDepthTexture();\n            if(nc::atmosphere::bridge::resolve) post=nc::atmosphere::bridge::resolve(scene,camera,*post,postDepth,hasShadowAtlas?&shadowAtlasFramebuffer.getDepthTexture():nullptr,fs_shadows.atlasRect,MAX_SHADOW_ATLAS_SLOTS,fixedResWidth,fixedResHeight);\n            if(nc::temporal::bridge::resolve) post=nc::temporal::bridge::resolve(scene,camera,*post,postDepth,fixedResWidth,fixedResHeight);\n${nc_blit_destination}\n        }" nc_render "${nc_render}")
set(nc_shadow_anchor "    light.worldUp = (transform.worldRotation * light.getLocalSpotProjectionUp()).normalized();")
string(FIND "${nc_render}" "${nc_shadow_anchor}" nc_shadow_found)
if(nc_shadow_found LESS 0)
 message(FATAL_ERROR "Review optional world-space shadow projection overlay")
endif()
string(REPLACE "${nc_shadow_anchor}" "${nc_shadow_anchor}\n    if(hasShadows && light.intensity>0 && nc::shadow::bridge::project && nc::shadow::bridge::project(scene,light)){\n        updateCameraFrustumPlanes(light.cameras[0].lightViewProjectionMatrix,light.cameras[0].frustumPlanes);\n        return;\n    }" nc_render "${nc_render}")
set(nc_overlay "${CMAKE_BINARY_DIR}/nc-world-gi/RenderSystem.cpp")
set(nc_size_bind "            depthRender.applyUniformBlock(mesh.submeshes[i].slotVSDepthParams, sizeof(float) * 32, &vsDepthParams);")
set(nc_draw_size "drawShadowCasters(light,0,PIP_DEPTH);")
set(nc_size_light_loop "int l=0;l<shadowLightCount;++l")
if(nc_doriax_085)
    set(nc_size_bind "            depthRender.applyUniformBlock(mesh.submeshes[i].slotVSDepthParams, std::min((unsigned int)sizeof(vs_depth_t), mesh.submeshes[i].sizeVSDepthParams), &vsDepthParams);")
    set(nc_draw_size "drawShadowCasters(light,0,PIP_DEPTH,1+light.shadowMapIndex);")
    set(nc_size_light_loop "size_t l=0;l<lights->size();++l")
endif()
set(nc_size_pass "        // Point shadows keep the packed-color depth per-face pass (PIP_DEPTH).")
foreach(anchor IN ITEMS "${nc_size_bind}" "${nc_size_pass}")
 string(FIND "${nc_render}" "${anchor}" found)
 if(found LESS 0)
  message(FATAL_ERROR "Review caster-size shadow metadata overlay: ${anchor}")
 endif()
endforeach()
string(REPLACE "${nc_size_bind}" "${nc_size_bind}\n            nc::shadow_size::bridge::bind(scene,mesh,depthRender,mesh.submeshes[i].depthShader->shaderData);" nc_render "${nc_render}")
string(REPLACE "${nc_size_pass}" "        if(nc::shadow_size::bridge::begin && nc::shadow_size::bridge::end){\n            for(${nc_size_light_loop}){auto& light=lights->getComponentFromIndex(l);\n                if(light.type==LightType::DIRECTIONAL && light.intensity>0 && light.shadows && light.shadowMapIndex>=0 && nc::shadow_size::bridge::begin(scene,light)){\n                    ${nc_draw_size}nc::shadow_size::bridge::end(scene);\n                }\n            }\n        }\n${nc_size_pass}" nc_render "${nc_render}")
if(nc_doriax_085)
    string(REPLACE "nc::shadow_size::bridge::end(scene);" "nc::shadow_size::bridge::end(scene);\n                    if(nc::shadow_size::bridge::beginIds && nc::shadow_size::bridge::beginIds(scene,0,0,true)){\n                        ${nc_draw_size}nc::shadow_size::bridge::endIds(scene);\n                    }" nc_render "${nc_render}")
    set(nc_resolve_anchor "            if(nc::atmosphere::bridge::resolve) post=")
    set(nc_receiver_pass [=[
            if(isMainCamera && nc::shadow_size::bridge::beginIds && nc::shadow_size::bridge::beginIds(scene,fixedResWidth,fixedResHeight,false)){
                const auto savedResolution=passResolution;
                passResolution=Vector2(float(fixedResWidth),float(fixedResHeight));
                auto transforms=scene->getComponentArray<Transform>();
                for(std::size_t i=0;i<transforms->size();++i){
                    auto& transform=transforms->getComponentFromIndex(i);
                    const auto entity=transforms->getEntity(i);
                    auto* mesh=scene->findComponent<MeshComponent>(entity);
                    if(!mesh||!transform.visibleInHierarchy||mesh->transparent)continue;
                    if(!mesh->customShader.empty()&&mesh->customDepthShader.empty())continue;
                    auto* instmesh=scene->findComponent<InstancedMeshComponent>(entity);
                    auto* terrain=scene->findComponent<TerrainComponent>(entity);
                    auto* tilemap=scene->findComponent<TilemapComponent>(entity);
                    vs_depth_t params={transform.modelMatrix,camera.viewProjectionMatrix,camera.viewProjectionMatrix*transform.modelMatrix};
                    drawMeshDepth(*mesh,transform,camera.farClip,camera.frustumPlanes,params,instmesh,terrain,tilemap,true,PIP_DEPTH,0,&mainLodView);
                }
                nc::shadow_size::bridge::endIds(scene);
                passResolution=savedResolution;
            }
]=])
    string(REPLACE "${nc_resolve_anchor}" "${nc_receiver_pass}${nc_resolve_anchor}" nc_render "${nc_render}")
endif()

set(nc_render "#include \"${NC_ROOT}/src/doriax/ShadowSizeBridge.h\"\n#include \"${NC_ROOT}/src/doriax/SurfaceMaterialBridge.h\"\n${nc_render}")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/nc-world-gi")
include("${NC_ROOT}/cmake/HdrRenderOverlay.cmake")
file(CONFIGURE OUTPUT "${nc_overlay}" CONTENT "#include \"${NC_ROOT}/src/doriax/WorldGIBridge.h\"\n#include \"${NC_ROOT}/src/doriax/TemporalBridge.h\"\n#include \"${NC_ROOT}/src/doriax/ShadowBridge.h\"\n#include \"${NC_ROOT}/src/doriax/AtmosphereBridge.h\"\n${nc_render}" @ONLY)
get_target_property(nc_engine_sources doriax SOURCES)
file(READ "${DORIAX_ROOT}/core/Engine.cpp" nc_frame_source)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    string(REPLACE "std::max(1u, std::thread::hardware_concurrency() - 1)" "std::max(1u, std::min(4u, std::max(1u, std::thread::hardware_concurrency()) - 1))" nc_frame_source "${nc_frame_source}")
endif()
string(REPLACE "Engine::onDraw.call();" "Engine::onDraw.call();\n    if(nc::gi::bridge::frame) nc::gi::bridge::frame(nullptr,true);" nc_frame_source "${nc_frame_source}")
string(REPLACE "SystemRender::commit();" "if(nc::gi::bridge::frame) nc::gi::bridge::frame(nullptr,false);\n    if(nc::gi::bridge::afterFrame) nc::gi::bridge::afterFrame();\n    if(nc::hdr::bridge::frame) nc::hdr::bridge::frame();\n    SystemRender::commit();" nc_frame_source "${nc_frame_source}")
set(nc_frame_overlay "${CMAKE_BINARY_DIR}/nc-world-gi/Engine.cpp")
file(CONFIGURE OUTPUT "${nc_frame_overlay}" CONTENT "#include \"${NC_ROOT}/src/doriax/WorldGIBridge.h\"\n#include \"${NC_ROOT}/src/doriax/HdrBridge.h\"\n${nc_frame_source}" @ONLY)
if(nc_doriax_085)
    # The engine's Lua package table is absent when NoContent disables its bindings.
    file(READ "${DORIAX_ROOT}/core/script/LuaBinding.cpp" nc_lua_source)
    set(nc_lua_setup "    configureProjectLuaLoader();\n    registerHelpersFunctions(luastate);\n\n    collectLoadedModuleNames(luastate, baselineLuaModules);")
    string(FIND "${nc_lua_source}" "${nc_lua_setup}" nc_lua_anchor)
    if(nc_lua_anchor LESS 0)
        message(FATAL_ERROR "Review NoContent's disabled Doriax Lua bindings")
    endif()
    string(REPLACE "${nc_lua_setup}" "#ifndef DISABLE_LUA_BINDINGS\n${nc_lua_setup}\n#endif" nc_lua_source "${nc_lua_source}")
    set(nc_lua_overlay "${CMAKE_BINARY_DIR}/nc-world-gi/LuaBinding.cpp")
    file(CONFIGURE OUTPUT "${nc_lua_overlay}" CONTENT "${nc_lua_source}" @ONLY)
    set_source_files_properties("${nc_lua_overlay}" PROPERTIES INCLUDE_DIRECTORIES "${DORIAX_ROOT}/core/script")
endif()
file(READ "${DORIAX_ROOT}/core/subsystem/PhysicsSystem.cpp" nc_physics_source)
set(nc_physics_update "world3D.Update(fixedStep, cCollisionSteps, temp_allocator, job_system);")
string(FIND "${nc_physics_source}" "${nc_physics_update}" nc_physics_anchor)
if(nc_physics_anchor LESS 0)
    message(FATAL_ERROR "Review Jolt diagnostic hook after the PhysicsSystem update changed.")
endif()
set(nc_physics_sample [=[
        namespace diag=nc::diagnostics;
        using Clock=std::chrono::steady_clock;
        static thread_local unsigned measuredTicks=0;
        const bool sample=diag::debugging() && (++measuredTicks%120==0 || diag::tracing());
        const auto started=sample?Clock::now():Clock::time_point{};
        const auto result=world3D.Update(fixedStep, cCollisionSteps, temp_allocator, job_system);
        if(result!=JPH::EPhysicsUpdateError::None)
            diag::log(diag::Level::error,"PHY","jolt_step_flags",std::to_string(static_cast<unsigned>(result)),{},{},"NC-PHY-002");
        if(sample){
            const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-started).count();
            diag::log(diag::Level::debug,"PERF","jolt_update_cpu_ms",std::to_string(ms),
                      {},"bodies="+std::to_string(bodies3d->size())+" constraints="+std::to_string(joints3d->size()));
        }
]=])
string(REPLACE "${nc_physics_update}" "${nc_physics_sample}" nc_physics_source "${nc_physics_source}")
set(nc_physics_overlay "${CMAKE_BINARY_DIR}/nc-world-gi/PhysicsSystem.cpp")
file(CONFIGURE OUTPUT "${nc_physics_overlay}" CONTENT "#include <chrono>\n#include \"${NC_ROOT}/src/diagnostics/Diagnostics.h\"\n${nc_physics_source}" @ONLY)
set(nc_overlay_sources "")
foreach(nc_source IN LISTS nc_engine_sources)
    if(nc_source MATCHES "(^|/)core/subsystem/RenderSystem.cpp$")
        list(APPEND nc_overlay_sources "${nc_overlay}")
    elseif(nc_source MATCHES "(^|/)core/Engine.cpp$")
        list(APPEND nc_overlay_sources "${nc_frame_overlay}")
    elseif(nc_lua_overlay AND nc_source MATCHES "(^|/)core/script/LuaBinding.cpp$")
        list(APPEND nc_overlay_sources "${nc_lua_overlay}")
    elseif(nc_source MATCHES "(^|/)core/subsystem/PhysicsSystem.cpp$")
        list(APPEND nc_overlay_sources "${nc_physics_overlay}")
    else()
        list(APPEND nc_overlay_sources "${nc_source}")
    endif()
endforeach()
set_property(TARGET doriax PROPERTY SOURCES "${nc_overlay_sources}")
target_link_libraries(doriax PRIVATE nc_diagnostics)
include("${NC_ROOT}/cmake/HdrBackendOverlay.cmake")
target_include_directories(doriax PRIVATE "${DORIAX_ROOT}/core/subsystem")

get_target_property(nc_sokol_sources sokol SOURCES)
set(nc_sokol_overlay "")
foreach(nc_source IN LISTS nc_sokol_sources)
    if(nc_source MATCHES "(^|/)sokol.cpp$")
        set(nc_sokol_file "${CMAKE_BINARY_DIR}/nc-world-gi/sokol.cpp")
        set(nc_sokol_include "#include \"${DORIAX_ROOT}/libs/sokol/sokol.cpp\"")
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            # Header GL_VERSION_* macros describe the SDK, not the live GPU.
            # Use the library's existing TexImage fallback and never reference
            # GL4.2 immutable storage or GL4.3 compute/views in the GL4.1 build.
            file(READ "${DORIAX_ROOT}/libs/sokol/sokol_gfx.h" nc_sg_header)
            set(nc_sg_anchor "    // optional GL loader definitions (only on Win32)")
            string(FIND "${nc_sg_header}" "${nc_sg_anchor}" nc_sg_found)
            if(nc_sg_found LESS 0)
                message(FATAL_ERROR "Review GL4.1 Sokol feature overlay")
            endif()
            string(REPLACE "${nc_sg_anchor}" "    #undef _SOKOL_GL_HAS_COMPUTE\n    #undef _SOKOL_GL_HAS_TEXVIEWS\n    #undef _SOKOL_GL_HAS_TEXSTORAGE\n    #undef _SOKOL_GL_HAS_BASEINSTANCE\n${nc_sg_anchor}" nc_sg_header "${nc_sg_header}")
            foreach(feature compute gl_texture_views draw_base_instance)
                string(REGEX REPLACE "_sg.features.${feature} = version >= [0-9]+;" "_sg.features.${feature} = false;" nc_sg_header "${nc_sg_header}")
            endforeach()
            file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/nc-world-gi/sokol_gfx.h" CONTENT "${nc_sg_header}" @ONLY)
            file(READ "${DORIAX_ROOT}/libs/sokol/sokol.cpp" nc_sokol_include)
            string(REPLACE "#include \"sokol_gfx.h\"" "#include \"${CMAKE_BINARY_DIR}/nc-world-gi/sokol_gfx.h\"" nc_sokol_include "${nc_sokol_include}")
        endif()
        file(CONFIGURE OUTPUT "${nc_sokol_file}" CONTENT "${nc_sokol_include}\n#ifdef SOKOL_VULKAN\nextern \"C\" void* ncGIGetVkCommandBuffer(){if(!sg_isvalid()||!_sg.vk.dev)return nullptr;_sg_vk_acquire_frame_command_buffers();return (void*)_sg.vk.frame.cmd_buf;}\nextern \"C\" void* ncGIGetVkDevice(){return (void*)_sg.vk.dev;}\nextern \"C\" void* ncGIGetVkPhysicalDevice(){return (void*)_sg.vk.phys_dev;}\n#endif\n" @ONLY)
        list(APPEND nc_sokol_overlay "${nc_sokol_file}")
    else()
        list(APPEND nc_sokol_overlay "${nc_source}")
    endif()
endforeach()
set_property(TARGET sokol PROPERTY SOURCES "${nc_sokol_overlay}")

# Keep the installed engine untouched. Bound Jolt workers to leave a two-core
# machine responsive; the simulation still advances on its fixed engine step.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    file(READ "${DORIAX_ROOT}/core/subsystem/PhysicsSystem.cpp" nc_physics)
    set(nc_workers_anchor "const int workers = (cores > 1) ? (int)(cores - 1) : 1;")
    string(FIND "${nc_physics}" "${nc_workers_anchor}" nc_workers_found)
    if(nc_workers_found LESS 0)
        message(FATAL_ERROR "Review Jolt worker pool overlay for this Doriax version")
    endif()
    string(REPLACE "${nc_workers_anchor}" "const int workers = cores > 2 ? int(std::min(cores - 1, 4u)) : 0;" nc_physics "${nc_physics}")
    set(nc_physics_file "${CMAKE_BINARY_DIR}/nc-world-gi/PhysicsSystem.cpp")
    file(CONFIGURE OUTPUT "${nc_physics_file}" CONTENT "${nc_physics}" @ONLY)
    get_target_property(nc_physics_sources doriax SOURCES)
    list(FILTER nc_physics_sources EXCLUDE REGEX "(^|/)core/subsystem/PhysicsSystem.cpp$")
    list(APPEND nc_physics_sources "${nc_physics_file}")
    set_property(TARGET doriax PROPERTY SOURCES "${nc_physics_sources}")
endif()
