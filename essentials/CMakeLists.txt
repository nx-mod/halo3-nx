# essentials - Halo 3 Essentials, disc 1: the bonus disc's menu with its videos, and Warthog Launch. The drawing, the settings and the
# updater are Halo 3's, from ../halo3/src.

cmake_minimum_required(VERSION 3.25)
# The version of this game: a release is the tag essentials-v<version>, and the updater compares it with this one.
set(ESSENTIALS_VERSION "1.0.0")
project(essentials VERSION ${ESSENTIALS_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# See halo3/CMakeLists.txt.
add_compile_definitions(REX_SINGLE_FP_MODE=1)

set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sdk" CACHE PATH "ReXGlue SDK")
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
rexglue_project(essentials OUTPUT_DIR generated)

set(HALO3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../halo3")
set(ESSENTIALS_SOURCES
    src/main.cpp
    src/essentials_hooks.cpp
    src/essentials_next_program.cpp
    ${HALO3_DIR}/src/halo3_settings.cpp
    ${HALO3_DIR}/src/halo3_gpu.cpp
    ${HALO3_DIR}/src/halo3_shaders.cpp
    ${HALO3_DIR}/src/halo3_traductor.cpp
    ${HALO3_DIR}/src/halo3_shader_library.cpp
    ${HALO3_DIR}/src/halo3_captura.cpp
    ${HALO3_DIR}/src/halo3_config.cpp
    ${HALO3_DIR}/src/halo3_first_run.cpp
    ${HALO3_DIR}/src/halo3_update.cpp
)
set_source_files_properties(${HALO3_DIR}/src/halo3_update.cpp PROPERTIES COMPILE_DEFINITIONS "HALO3_VERSION=\"${ESSENTIALS_VERSION}\"")
add_executable(essentials ${ESSENTIALS_SOURCES})
rexglue_setup_target(essentials)

# What Halo 3's sources include by its name: the shader translator's prelude, the settings file.
set(ESSENTIALS_MADE "${CMAKE_CURRENT_BINARY_DIR}/made")
set(ESSENTIALS_PRELUDE "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/XenosRecomp/shader_common.glsl")
set(ESSENTIALS_TOML_FILE "${CMAKE_CURRENT_SOURCE_DIR}/essentials.toml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ESSENTIALS_PRELUDE}" "${ESSENTIALS_TOML_FILE}")
file(READ "${ESSENTIALS_PRELUDE}" ESSENTIALS_PRELUDE_GLSL)
file(CONFIGURE OUTPUT "${ESSENTIALS_MADE}/halo3_preludio_glsl.h"
     CONTENT "#pragma once\ninline constexpr char kPreludioGlsl[] = R\"preludio(@ESSENTIALS_PRELUDE_GLSL@)preludio\";\n" @ONLY)
file(READ "${ESSENTIALS_TOML_FILE}" ESSENTIALS_TOML)
file(CONFIGURE OUTPUT "${ESSENTIALS_MADE}/halo3_toml.h"
     CONTENT "#pragma once\ninline constexpr char kHalo3Toml[] = R\"toml(@ESSENTIALS_TOML@)toml\";\n" @ONLY)
target_include_directories(essentials PRIVATE "${ESSENTIALS_MADE}" "${HALO3_DIR}/src" "${REXSDK_DIR}/src")

if(REXGLUE_PLATFORM_SWITCH)
    option(ESSENTIALS_LTO "Link-time optimization of the game's code" OFF)
    if(ESSENTIALS_LTO)
        foreach(_target essentials_recompiled essentials)
            if(TARGET ${_target})
                target_compile_options(${_target} PRIVATE -flto -fno-fat-lto-objects)
            endif()
        endforeach()
        target_link_options(essentials PRIVATE -flto=2 -flto-partition=balanced)
    endif()
    set(ESSENTIALS_ICON_ARG)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
        set(ESSENTIALS_ICON_ARG ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
    endif()
    target_link_libraries(essentials PRIVATE jpeg)  # icon.jpg (switch-libjpeg-turbo)
    rexglue_switch_add_nro(essentials NAME "Halo 3 Essentials" AUTHOR "nx-mod" VERSION "${ESSENTIALS_VERSION}" ${ESSENTIALS_ICON_ARG})
endif()
