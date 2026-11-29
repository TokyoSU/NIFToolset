# CMakeList.txt : Top-level CMake project file, do global configuration
# and include sub-projects here.
#
cmake_minimum_required (VERSION 3.16)

# Auto-detect vcpkg toolchain BEFORE project() — required for CMake GUI and
# command-line builds that do not pass -DCMAKE_TOOLCHAIN_FILE explicitly.
# Priority:
#   1. Already set by user (CMake GUI / -DCMAKE_TOOLCHAIN_FILE=...)
#   2. VCPKG_ROOT environment variable
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VCPKG_ROOT})
        set(CMAKE_TOOLCHAIN_FILE
            "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
            CACHE STRING "vcpkg toolchain file" FORCE)
        message(STATUS "[vcpkg] Toolchain auto-detected from VCPKG_ROOT: ${CMAKE_TOOLCHAIN_FILE}")
    else()
        message(WARNING
            "[vcpkg] VCPKG_ROOT is not set and CMAKE_TOOLCHAIN_FILE was not provided. "
            "Set the VCPKG_ROOT environment variable or pass "
            "-DCMAKE_TOOLCHAIN_FILE=<vcpkg_root>/scripts/buildsystems/vcpkg.cmake")
    endif()
endif()

project ("NIFToolset")

# MSVC runtime is selected below from BUILD_SHARED_LIBS unless explicitly set
# by the user/toolchain via CMAKE_MSVC_RUNTIME_LIBRARY.

# Consistent, low-noise configure/build diagnostics used by all subdirectories.
function(nif_status TEXT)
    message(STATUS "[NIFToolset] ${TEXT}")
endfunction()

nif_status("============================================================")
nif_status("Configuring NIFToolset")
nif_status("Generator       : ${CMAKE_GENERATOR}")
nif_status("C++ compiler    : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
if(CMAKE_CONFIGURATION_TYPES)
    nif_status("Configurations  : ${CMAKE_CONFIGURATION_TYPES}")
elseif(CMAKE_BUILD_TYPE)
    nif_status("Build type      : ${CMAKE_BUILD_TYPE}")
else()
    nif_status("Build type      : <not specified>")
endif()
nif_status("Source directory : ${NIFToolset_SOURCE_DIR}")
nif_status("Binary directory : ${NIFToolset_BINARY_DIR}")

# Register custom Find modules (FindBASS.cmake, etc.)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

# Set ON for DLL (.dll), OFF for static (.lib) — default to shared
option(BUILD_SHARED_LIBS "Build shared libraries" OFF)
option(ENABLE_SDM_SHUTDOWN_ASSERT "Enable SDM shutdown assert" OFF)
option(NI_BUILD_NATIVE "Build the NIFToolset.Native C# bindings" OFF)

# Control the MSVC CRT linkage from BUILD_SHARED_LIBS by default.
# /MD = dynamic CRT, /MT = static CRT.
if(MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    if(BUILD_SHARED_LIBS)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    else()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# Ensure x64 link steps keep using x64 system/runtime libraries even if the
# surrounding shell was initialized for x86 tools.
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND DEFINED ENV{VCToolsInstallDir} AND DEFINED ENV{WindowsSdkDir} AND DEFINED ENV{WindowsSDKVersion})
    set(_nif_x64_link_libpaths
        "$ENV{VCToolsInstallDir}ATLMFC\\lib\\x64"
        "$ENV{VCToolsInstallDir}lib\\x64"
        "$ENV{WindowsSdkDir}Lib\\$ENV{WindowsSDKVersion}ucrt\\x64"
        "$ENV{WindowsSdkDir}Lib\\$ENV{WindowsSDKVersion}um\\x64")
    foreach(_nif_link_libpath IN LISTS _nif_x64_link_libpaths)
        add_link_options("/LIBPATH:${_nif_link_libpath}")
    endforeach()
endif()

# bgfx is the only renderer backend supported by this tree.
add_compile_definitions(NI_RENDERER_BGFX)

# Use native MSVC STL instead of stlport
add_compile_definitions(EE_USE_NATIVE_STL) # stlport is no longer supported, but this definition is still used in some places to conditionally compile code that depends on the STL.
if(ENABLE_SDM_SHUTDOWN_ASSERT)
    add_compile_definitions(ENABLE_SDM_SHUTDOWN_ASSERT)
endif()
add_compile_definitions(EE_GAMEBRYO_VERSION="4.0.0.57") # Gamebryo version used for conditional compilation (e.g. to exclude code for older versions)

# Enable multi-threaded compilation for MSVC (/MP) and
# explicit parallel job count for Ninja.
if(MSVC)
    # /MP: compile multiple source files in parallel within a single target.
    # Omit the number to let MSVC use all logical cores automatically.
    # /Zc:__cplusplus: make __cplusplus report the selected C++ language
    # standard. bx/bgfx requires this on MSVC and rejects the legacy 199711L
    # value exposed without the switch.
    # /Zc:preprocessor: enable the conforming MSVC preprocessor. bx also
    # requires this mode and rejects the legacy preprocessor implementation.
    add_compile_options(/MP /Zc:__cplusplus /Zc:preprocessor)
endif()

# Define global preprocessor definitions for all targets based on build configuration
add_compile_definitions(
    $<$<CONFIG:Debug>:NIDEBUG>
    $<$<CONFIG:Debug>:EE_EFD_CONFIG_DEBUG>
    $<$<CONFIG:Debug>:EE_CONFIG_DEBUG>
    $<$<CONFIG:Debug>:_LIB>
    $<$<CONFIG:Release>:NIRELEASE>
    $<$<CONFIG:Release>:EE_EFD_CONFIG_RELEASE>
    $<$<CONFIG:Release>:EE_CONFIG_RELEASE>
    $<$<CONFIG:Release>:_LIB>
    $<$<CONFIG:RelWithDebInfo>:NIRELEASE>
    $<$<CONFIG:RelWithDebInfo>:NIDEBUG>
    $<$<CONFIG:RelWithDebInfo>:EE_EFD_CONFIG_RELEASE>
    $<$<CONFIG:RelWithDebInfo>:EE_EFD_CONFIG_DEBUG>
    $<$<CONFIG:RelWithDebInfo>:EE_CONFIG_DEBUG>
    $<$<CONFIG:RelWithDebInfo>:EE_CONFIG_RELEASE>
    $<$<CONFIG:RelWithDebInfo>:_LIB>
    $<$<CONFIG:MinSizeRel>:NIRELEASE>
    $<$<CONFIG:MinSizeRel>:EE_EFD_CONFIG_RELEASE>
    $<$<CONFIG:MinSizeRel>:EE_CONFIG_RELEASE>
    $<$<CONFIG:MinSizeRel>:_LIB>
)

# Set default install location to <source>/install
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/install" CACHE PATH "Default install path" FORCE)
endif()

# Include install helper function (ni_install_target)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/NiInstall.cmake")

# Configuration summary before descending into the library tree.
if(BUILD_SHARED_LIBS)
    set(_nif_library_mode "shared libraries (.dll)")
else()
    set(_nif_library_mode "static libraries (.lib)")
endif()
nif_status("Library mode     : ${_nif_library_mode}")
if(MSVC)
    if(DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
        nif_status("MSVC runtime    : ${CMAKE_MSVC_RUNTIME_LIBRARY}")
    else()
        nif_status("MSVC runtime    : <toolchain default>")
    endif()
endif()
nif_status("Renderer         : bgfx (NI_RENDERER_BGFX)")
nif_status("Gamebryo version : 4.0.0.57")
nif_status("Install prefix   : ${CMAKE_INSTALL_PREFIX}")
if(ENABLE_SDM_SHUTDOWN_ASSERT)
    nif_status("SDM shutdown assert: enabled")
else()
    nif_status("SDM shutdown assert: disabled")
endif()
nif_status("------------------------------------------------------------")

# Include sub-projects
add_subdirectory("Foundation")
add_subdirectory("CoreRuntime")
add_subdirectory("GameFramework")
add_subdirectory("Bindings")

# Keep the final configure result easy to spot in large FetchContent builds.
nif_status("Configuration complete. Build files are ready in: ${NIFToolset_BINARY_DIR}")
nif_status("============================================================")
