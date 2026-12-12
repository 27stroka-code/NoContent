include(FetchContent)
FetchContent_Declare(nc_wamr
    URL https://codeload.github.com/bytecodealliance/wasm-micro-runtime/tar.gz/refs/tags/WAMR-2.4.5
    URL_HASH SHA256=1ab09d51099f276ca4a1d6629f6b589aab2bd0caa01445e05031a4bed22c199b)
FetchContent_GetProperties(nc_wamr)
if(NOT nc_wamr_POPULATED)
    FetchContent_Populate(nc_wamr)
endif()
set(WAMR_ROOT_DIR "${nc_wamr_SOURCE_DIR}")
set(WAMR_BUILD_PLATFORM windows)
set(WAMR_BUILD_INTERP 1)
# WAMR 2.4.5's fast MSVC interpreter does not meter switch dispatch.
set(WAMR_BUILD_FAST_INTERP 0)
set(WAMR_BUILD_INSTRUCTION_METERING 1)
set(WAMR_BUILD_AOT 0)
set(WAMR_BUILD_JIT 0)
set(WAMR_BUILD_FAST_JIT 0)
set(WAMR_BUILD_LIBC_WASI 0)
set(WAMR_BUILD_LIBC_BUILTIN 0)
set(WAMR_BUILD_SIMD 0)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)
include("${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake")
add_library(nc_scenario_wasm STATIC ${WAMR_RUNTIME_LIB_SOURCE})
target_include_directories(nc_scenario_wasm PUBLIC "${WAMR_ROOT_DIR}/core/iwasm/include")

target_compile_definitions(nc_scenario_wasm PRIVATE WASM_RUNTIME_API_EXTERN=)

configure_file("${WAMR_ROOT_DIR}/LICENSE" "${CMAKE_BINARY_DIR}/Release/nc-scenario-LICENSE.txt" COPYONLY)
