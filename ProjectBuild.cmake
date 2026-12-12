set(NC_ROOT "${PROJECT_ROOT}")
if(NOT CPP_EXCEPTIONS_ENABLED)
    message(FATAL_ERROR "NoContent requires -DCPP_EXCEPTIONS_ENABLED=ON so Jolt does not export _HAS_EXCEPTIONS=0 into C++ STL shared with the core libraries.")
endif()
include("${NC_ROOT}/cmake/CoreTargets.cmake")
include("${NC_ROOT}/cmake/WorldGIOverlay.cmake")
if(WIN32)
    set(nc_launcher "${NC_ROOT}/src/platform/Launcher.cpp")
else()
    set(nc_launcher "${NC_ROOT}/src/platform/LauncherLinux.cpp")
endif()

# Replace Doriax's recursive glob: a new lab/test main.cpp must never enter the game.
set_property(TARGET ${DORIAX_TARGET} PROPERTY SOURCES
    "${NC_ROOT}/src/main.cpp"
    ${nc_launcher}
    "${NC_ROOT}/src/platform/ModLocalization.cpp"
    "${NC_ROOT}/src/platform/GraphicsCapabilities.cpp"
    "${NC_ROOT}/src/platform/GLPlatform.cpp"
    "${NC_ROOT}/src/doriax/WorldView.cpp"
    "${NC_ROOT}/src/doriax/PlayerAvatar.cpp"
    "${NC_ROOT}/src/doriax/PlayerPresentation.cpp"
    "${NC_ROOT}/src/doriax/WorldSky.cpp"
    "${NC_ROOT}/src/doriax/SunShafts.cpp"
    "${NC_ROOT}/src/doriax/DirectionalShadowVolume.cpp"
    "${NC_ROOT}/src/doriax/WorkspaceView.cpp"
    "${NC_ROOT}/src/doriax/BrowserWorkspace.cpp"
    "${NC_ROOT}/src/doriax/WorldGIRender.cpp"
    "${NC_ROOT}/src/doriax/MeshSceneReader.cpp"
    "${NC_ROOT}/src/doriax/WorldSceneCapture.cpp"
    "${NC_ROOT}/src/doriax/WorldTextureCapture.cpp"
    "${NC_ROOT}/src/doriax/WorldGIFilter.cpp"
    "${NC_ROOT}/src/doriax/TemporalAA.cpp"
    "${NC_ROOT}/src/doriax/WorldGIProfiler.cpp"
    "${NC_ROOT}/src/doriax/Presentation.cpp"
    "${NC_ROOT}/src/doriax/ScenarioMediaView.cpp"
    "${NC_ROOT}/src/doriax/ParticleEffects.cpp"
    "${NC_ROOT}/src/doriax/LightingProfiles.cpp"
    "${NC_ROOT}/src/doriax/HdrPipeline.cpp"
    "${NC_ROOT}/src/doriax/ShaderSDK.cpp"
    "${NC_ROOT}/src/doriax/MaterialRenderer.cpp"
    "${NC_ROOT}/src/doriax/WorldMaterials.cpp"
    "${NC_ROOT}/src/doriax/MinecraftView.cpp"
    "${NC_ROOT}/src/doriax/WorldRegions.cpp"
    "${NC_ROOT}/src/doriax/DoriaxPhysics.cpp"
    "${NC_ROOT}/src/tests/PhysicsChecks.cpp"
    "${NC_ROOT}/src/tests/WorkspaceChecks.cpp"
    "${NC_ROOT}/src/tests/SandboxChecks.cpp"
    "${NC_ROOT}/src/tests/GraphicsCapture.cpp"
    "${NC_ROOT}/src/tests/GIChecks.cpp"
    "${NC_ROOT}/src/tests/LightingSceneChecks.cpp"
    "${NC_ROOT}/src/tests/PlayerAvatarChecks.cpp"
    "${NC_ROOT}/src/tests/CameraAnimationChecks.cpp"
    "${NC_ROOT}/src/tests/MaterialsChecks.cpp"
    ${PLATFORM_SOURCE} ${PLATFORM_RESOURCES})
if(WIN32 AND nc_doriax_085)
    file(READ "${DORIAX_ROOT}/platform/win/DoriaxWin.cpp" nc_win_backend)
    string(REPLACE "config.vsync = DORIAX_VSYNC_ENABLED != 0;" "config.vsync = configuredVsync();" nc_win_backend "${nc_win_backend}")
    string(REPLACE "swapIntervalEXT(DORIAX_VSYNC_ENABLED ? 1 : 0)" "swapIntervalEXT(configuredVsync() ? 1 : 0)" nc_win_backend "${nc_win_backend}")
    string(REPLACE "namespace {" "namespace {\nbool configuredVsync() {\n    char value[2]{};\n    if (GetEnvironmentVariableA(\"NC_VSYNC\",value,sizeof(value))==1 && (value[0]=='0'||value[0]=='1')) return value[0]=='1';\n    return DORIAX_VSYNC_ENABLED!=0;\n}\n" nc_win_backend "${nc_win_backend}")
    string(REPLACE "    config.className = WINDOW_CLASS_NAME;" "    config.className = WINDOW_CLASS_NAME;\n#ifndef DORIAX_WINDOW_ICON\n    config.icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));\n#endif" nc_win_backend "${nc_win_backend}")
    set(nc_win_file "${CMAKE_BINARY_DIR}/nc-world-gi/DoriaxWin.cpp")
    file(CONFIGURE OUTPUT "${nc_win_file}" CONTENT "${nc_win_backend}" @ONLY)
    get_target_property(nc_app_sources ${DORIAX_TARGET} SOURCES)
    list(FILTER nc_app_sources EXCLUDE REGEX "(^|/)platform/win/DoriaxWin.cpp$")
    list(APPEND nc_app_sources "${nc_win_file}")
    set_property(TARGET ${DORIAX_TARGET} PROPERTY SOURCES "${nc_app_sources}")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    file(READ "${DORIAX_ROOT}/platform/linux/DoriaxLinux.cpp" nc_linux_backend)
    string(REPLACE "DORIAX_VSYNC_ENABLED ? 1 : 0" "(std::getenv(\"NC_VSYNC\") ? std::getenv(\"NC_VSYNC\")[0]!='0' : DORIAX_VSYNC_ENABLED) ? 1 : 0" nc_linux_backend "${nc_linux_backend}")
    set(nc_linux_file "${CMAKE_BINARY_DIR}/nc-world-gi/DoriaxLinux.cpp")
    file(CONFIGURE OUTPUT "${nc_linux_file}" CONTENT "#include <cstdlib>\n${nc_linux_backend}" @ONLY)
    get_target_property(nc_app_sources ${DORIAX_TARGET} SOURCES)
    list(FILTER nc_app_sources EXCLUDE REGEX "(^|/)platform/linux/DoriaxLinux.cpp$")
    list(APPEND nc_app_sources "${nc_linux_file}")
    set_property(TARGET ${DORIAX_TARGET} PROPERTY SOURCES "${nc_app_sources}")
endif()
target_link_libraries(${DORIAX_TARGET} PRIVATE nc_core nc_mods nc_client nc_physics_jolt)
if(WIN32)
    add_dependencies(${DORIAX_TARGET} NoContentDiagnostics)
    target_link_libraries(${DORIAX_TARGET} PRIVATE shell32 gdiplus comctl32 imm32 uxtheme dwmapi dxgi d3d11 windowsapp)
endif()
target_compile_options(${DORIAX_TARGET} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_compile_definitions(${DORIAX_TARGET} PRIVATE NC_PROJECT_ROOT="${NC_ROOT}")
file(SHA256 "${DORIAX_ROOT}/core/Engine.cpp" nc_doriax_id)
string(SUBSTRING "${nc_doriax_id}" 0 16 nc_doriax_id)
target_compile_definitions(${DORIAX_TARGET} PRIVATE NC_DORIAX_BUILD="${nc_doriax_id}")
if(nc_doriax_085)
    target_compile_definitions(${DORIAX_TARGET} PRIVATE NC_DORIAX_VERSION="0.8.5")
    # Keep the capacity of shipped compound colliders and baked terrain batches.
    target_compile_definitions(doriax PUBLIC MAX_SHAPES_3D=10 MAX_SHAPE_VERTICES_3D=256 MAX_SHAPE_INDICES_3D=768)
else()
    target_compile_definitions(${DORIAX_TARGET} PRIVATE NC_DORIAX_LEGACY)
endif()

# Stable target definitions: unlike the engine's one-shot cache flags these survive reconfigure.
target_compile_definitions(doriax PRIVATE
    NO_LUA_INIT
    DISABLE_LUA_BINDINGS
    DORIAX_WINDOW_MODE=0
    NC_PROJECT_ROOT="${NC_ROOT}")

# Always copy edited data even when no C++ file changed. Each backend owns its own runtime directory.
if(CMAKE_CONFIGURATION_TYPES)
    set(nc_runtime "${CMAKE_BINARY_DIR}/$<CONFIG>")
else()
    set(nc_runtime "${CMAKE_BINARY_DIR}")
endif()
set(NC_DORIAX_LEGACY_SHADER_DIR "" CACHE PATH "Optional precompiled shader pack for the legacy Doriax build")
if(NOT nc_doriax_085 AND NC_DORIAX_LEGACY_SHADER_DIR)
    set(nc_legacy_shader_copy COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${NC_DORIAX_LEGACY_SHADER_DIR}" "${nc_runtime}/assets/shaders")
endif()
add_custom_target(nc_data ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${NC_ROOT}/assets" "${nc_runtime}/assets"
    ${nc_legacy_shader_copy}
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${NC_ROOT}/lua" "${nc_runtime}/lua"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${NC_ROOT}/mods" "${nc_runtime}/mods"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${NC_ROOT}/tools/gi-fixtures" "${nc_runtime}/gi-fixtures"
    VERBATIM)
add_dependencies(${DORIAX_TARGET} nc_data)
set_property(TARGET ${DORIAX_TARGET} PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:${DORIAX_TARGET}>")
