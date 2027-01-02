# mythic - Halo 3: Mythic, the second disc of Halo 3: ODST. The drawing, the settings and the sound hooks are Halo 3's, from ../halo3/src.

cmake_minimum_required(VERSION 3.25)
set(MYTHIC_VERSION "0.1.0")
project(mythic VERSION ${MYTHIC_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# See halo3/CMakeLists.txt.
add_compile_definitions(REX_SINGLE_FP_MODE=1)

set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sdk" CACHE PATH "ReXGlue SDK")
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
rexglue_project(mythic OUTPUT_DIR generated/default)

set(HALO3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../halo3")
set(MYTHIC_SOURCES
    src/main.cpp
    src/mythic_mixer.cpp
    ${HALO3_DIR}/src/halo3_settings.cpp
    ${HALO3_DIR}/src/halo3_gpu.cpp
    ${HALO3_DIR}/src/halo3_shaders.cpp
    ${HALO3_DIR}/src/halo3_traductor.cpp
    ${HALO3_DIR}/src/halo3_shader_library.cpp
    ${HALO3_DIR}/src/halo3_captura.cpp
    ${HALO3_DIR}/src/halo3_hooks.cpp
    ${HALO3_DIR}/src/halo3_config.cpp
    ${HALO3_DIR}/src/halo3_first_run.cpp
    ${HALO3_DIR}/src/halo3_hard_drive.cpp
)
add_executable(mythic ${MYTHIC_SOURCES})
rexglue_setup_target(mythic)

# What Halo 3's sources include by its name: the shader translator's prelude, the settings file and the generated headers.
set(MYTHIC_MADE "${CMAKE_CURRENT_BINARY_DIR}/made")
set(MYTHIC_PRELUDE "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/XenosRecomp/shader_common.glsl")
set(MYTHIC_TOML_FILE "${CMAKE_CURRENT_SOURCE_DIR}/mythic.toml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MYTHIC_PRELUDE}" "${MYTHIC_TOML_FILE}")
file(READ "${MYTHIC_PRELUDE}" MYTHIC_PRELUDE_GLSL)
file(CONFIGURE OUTPUT "${MYTHIC_MADE}/halo3_preludio_glsl.h"
     CONTENT "#pragma once\ninline constexpr char kPreludioGlsl[] = R\"preludio(@MYTHIC_PRELUDE_GLSL@)preludio\";\n" @ONLY)
file(READ "${MYTHIC_TOML_FILE}" MYTHIC_TOML)
file(CONFIGURE OUTPUT "${MYTHIC_MADE}/halo3_toml.h"
     CONTENT "#pragma once\ninline constexpr char kHalo3Toml[] = R\"toml(@MYTHIC_TOML@)toml\";\n" @ONLY)
foreach(_module default q10)
    file(CONFIGURE OUTPUT "${MYTHIC_MADE}/generated/${_module}/halo3_pch.h"
         CONTENT "#pragma once\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/generated/${_module}/mythic_pch.h\"\n" @ONLY)
endforeach()
target_include_directories(mythic PRIVATE "${MYTHIC_MADE}" "${HALO3_DIR}/src" "${REXSDK_DIR}/src")

# The equalizer's library is the same in both games.
if(TARGET mythic_Q10)
    target_sources(mythic_Q10 PRIVATE ${HALO3_DIR}/src/halo3_equalizer.cpp)
    target_include_directories(mythic_Q10 PRIVATE "${MYTHIC_MADE}" "${HALO3_DIR}/src")
endif()

if(REXGLUE_PLATFORM_SWITCH)
    option(MYTHIC_LTO "Link-time optimization of the game's code" OFF)
    if(MYTHIC_LTO)
        foreach(_target mythic_recompiled mythic)
            if(TARGET ${_target})
                target_compile_options(${_target} PRIVATE -flto -fno-fat-lto-objects)
            endif()
        endforeach()
        target_link_options(mythic PRIVATE -flto=2 -flto-partition=balanced)
    endif()
    set(MYTHIC_ICON_ARG)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
        set(MYTHIC_ICON_ARG ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
    endif()
    target_link_libraries(mythic PRIVATE jpeg)  # icon.jpg (switch-libjpeg-turbo)
    rexglue_switch_add_nro(mythic NAME "Halo 3: Mythic" AUTHOR "nx-mod" VERSION "${MYTHIC_VERSION}" ${MYTHIC_ICON_ARG})
endif()
