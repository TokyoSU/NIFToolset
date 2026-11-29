find_package(bgfx CONFIG REQUIRED)

add_library(NiBgfxRenderer
    BgfxDataStreamFactory.cpp
    BgfxDataStreamFactory.h
    BgfxRenderer.cpp
    BgfxRenderer.h
    NiBgfxContext.cpp
    NiBgfxContext.h
    NiBgfxMath.h
    NiBgfxRendererLibType.h
)

target_include_directories(NiBgfxRenderer
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(NiBgfxRenderer
    PUBLIC
        NiMain
        NiMesh
        bgfx::bgfx
)

if(TARGET NiParticle)
    target_link_libraries(NiBgfxRenderer PRIVATE NiParticle)
    target_compile_definitions(NiBgfxRenderer PRIVATE
        NIBGFX_ENABLE_PARTICLE_INSTANCING=1)
endif()

target_compile_definitions(NiBgfxRenderer
    PRIVATE
        $<$<BOOL:${BUILD_SHARED_LIBS}>:NIBGFXRENDERER_EXPORT>
        NI_USE_PCH
    INTERFACE
        $<$<BOOL:${BUILD_SHARED_LIBS}>:NIBGFXRENDERER_IMPORT>
)

set_target_properties(NiBgfxRenderer PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

# bgfx shader source is canonical; shaderc creates backend-specific binaries.
# The bgfx CMake package exports both the host shaderc executable target and
# the include path containing bgfx_shader.sh. Using those exported values keeps
# vcpkg native and cross-triplet layouts transparent to this project.
if(NOT TARGET bgfx::shaderc)
    message(FATAL_ERROR
        "bgfx::shaderc is unavailable. Enable the bgfx[tools] vcpkg feature.")
endif()

if(NOT DEFINED BGFX_SHADER_INCLUDE_PATH OR
   NOT EXISTS "${BGFX_SHADER_INCLUDE_PATH}/bgfx_shader.sh")
    message(FATAL_ERROR
        "The bgfx package did not expose a valid BGFX_SHADER_INCLUDE_PATH.")
endif()

set(NIBGFX_SHADER_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Shaders")
set(NIBGFX_SHADER_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/Shaders/bgfx")
set(NIBGFX_VARYING_DEF "${NIBGFX_SHADER_SOURCE_DIR}/varying.def.sc")

function(nibgfx_compile_shader SOURCE TYPE)
    get_filename_component(_name "${SOURCE}" NAME_WE)
    # Optional positional arguments: output basename, then shaderc defines.
    # This lets one source produce type-specialized variants without copying
    # hundreds of lines of shader code.
    if(ARGC GREATER 2)
        set(_name "${ARGV2}")
    endif()
    set(_define_args)
    if(ARGC GREATER 3)
        list(APPEND _define_args --define "${ARGV3}")
    endif()

    set(_out_dir "${NIBGFX_SHADER_BINARY_DIR}/${BACKEND}")
    set(_output "${_out_dir}/${_name}.bin")

    add_custom_command(
        OUTPUT "${_output}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_out_dir}"
        COMMAND bgfx::shaderc
            -f "${SOURCE}"
            -o "${_output}"
            --type "${TYPE}"
            --platform "${PLATFORM}"
            -p "${PROFILE}"
            --varyingdef "${NIBGFX_VARYING_DEF}"
            -i "${BGFX_SHADER_INCLUDE_PATH}"
            ${_define_args}
        DEPENDS "${SOURCE}" "${NIBGFX_VARYING_DEF}"
            "${NIBGFX_SHADER_SOURCE_DIR}/ni_texture_uv.sh"
            "${NIBGFX_SHADER_SOURCE_DIR}/ni_standard_lighting.sh"
            "${NIBGFX_SHADER_SOURCE_DIR}/ni_light_prepass.sh"
            "${NIBGFX_SHADER_SOURCE_DIR}/ni_vertex_fog.sh"
            "${NIBGFX_SHADER_SOURCE_DIR}/ni_vertex_lighting.sh" bgfx::shaderc
        VERBATIM
        COMMENT "Compiling bgfx ${BACKEND} ${TYPE} shader ${_name}"
    )
    set(_outputs ${_outputs} "${_output}" PARENT_SCOPE)
endfunction()

function(nibgfx_compile_set BACKEND PLATFORM PROFILE)
    set(_outputs)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_basic.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_instanced.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_particle.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_skinned.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_skinned_shadow.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_terrain.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_terrain.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_terrain.sc" fragment fs_ni_terrain_cube TERRAIN_SHADOW_CUBE=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_basic.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_basic.sc" fragment fs_ni_particle SOFT_PARTICLES=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_soft_depth.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_soft_depth.sc" fragment fs_ni_soft_depth_opaque SOFT_DEPTH_OPAQUE=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_lpp_light.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_basic.sc" fragment fs_ni_lpp_gbuffer LPP_GBUFFER=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_basic.sc" fragment fs_ni_lpp_final LPP_FINAL=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_basic.sc" fragment fs_ni_lpp_light LPP_LIGHT=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_terrain.sc" fragment fs_ni_terrain_lpp_gbuffer LPP_GBUFFER=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_terrain.sc" fragment fs_ni_terrain_lpp_final LPP_FINAL=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_decoration.sc" fragment fs_ni_decoration_lpp_gbuffer LPP_GBUFFER=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_decoration.sc" fragment fs_ni_decoration_lpp_final LPP_FINAL=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_extended.sc" fragment fs_ni_extended_lpp_gbuffer LPP_GBUFFER=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_extended.sc" fragment fs_ni_extended_lpp_final LPP_FINAL=1)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_extended.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_decoration.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_sky.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_sky.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_vsm_blur.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_vsm_blur.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_shadow.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_instanced_shadow.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_shadow.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_copy.sc" vertex)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/fs_ni_copy.sc" fragment)
    nibgfx_compile_shader("${NIBGFX_SHADER_SOURCE_DIR}/vs_ni_instanced.sc" vertex vs_ni_terrain_instanced TERRAIN_INSTANCED=1)
    set(NIBGFX_COMPILED_SHADERS ${NIBGFX_COMPILED_SHADERS} ${_outputs} PARENT_SCOPE)
endfunction()

set(NIBGFX_COMPILED_SHADERS)
if(WIN32)
    nibgfx_compile_set(dx11 windows s_5_0)
    nibgfx_compile_set(glsl windows 150)
else()
    nibgfx_compile_set(glsl linux 150)
endif()
nibgfx_compile_set(spirv linux spirv)
option(NIBGFX_BUILD_METAL_SHADERS "Compile Metal shaders" ${APPLE})
if(NIBGFX_BUILD_METAL_SHADERS)
    nibgfx_compile_set(metal osx metal)
endif()

add_custom_target(NiBgfxShaders DEPENDS ${NIBGFX_COMPILED_SHADERS})
add_dependencies(NiBgfxRenderer NiBgfxShaders)

target_compile_definitions(NiBgfxRenderer PRIVATE
    NIBGFX_DEFAULT_SHADER_ROOT="${NIBGFX_SHADER_BINARY_DIR}"
)

install(DIRECTORY "${NIBGFX_SHADER_BINARY_DIR}/"
    DESTINATION "bin/Shaders/bgfx"
    OPTIONAL
)
install(DIRECTORY "${NIBGFX_SHADER_SOURCE_DIR}/"
    DESTINATION "share/NIFToolset/Shaders/bgfx-source"
    FILES_MATCHING PATTERN "*.sc" PATTERN "*.sh"
)

ni_install_target(NiBgfxRenderer)
