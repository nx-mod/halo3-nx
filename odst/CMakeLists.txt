# odst - Halo 3: ODST. The drawing, the settings and the sound hooks are Halo 3's, from ../halo3/src.

cmake_minimum_required(VERSION 3.25)
# The three games share their releases, and with them the version: the one in ../halo3/CMakeLists.txt.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../halo3/CMakeLists.txt" ODST_VERSION REGEX "^set\\(HALO3_VERSION ")
string(REGEX REPLACE "^.*\"(.*)\".*$" "\\1" ODST_VERSION "${ODST_VERSION}")
project(odst VERSION ${ODST_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# See halo3/CMakeLists.txt.
add_compile_definitions(REX_SINGLE_FP_MODE=1)

set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sdk" CACHE PATH "ReXGlue SDK")
# The game's particle programs as C++ (tools/particles.sh <disc> odst). Without the file they are interpreted, which is slower.
set(ODST_PARTICLES "${CMAKE_CURRENT_SOURCE_DIR}/generated/particles.inc")
if(NOT EXISTS "${ODST_PARTICLES}")
    message(WARNING "No ${ODST_PARTICLES}: particles will be slower. Run tools/particles.sh.")
    set(ODST_PARTICLES "")
endif()
set(REXGLUE_X360_EXPORT_COMPILADOS "${ODST_PARTICLES}" CACHE FILEPATH "" FORCE)
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
rexglue_project(odst OUTPUT_DIR generated/default)

set(HALO3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../halo3")
set(ODST_SOURCES
    src/main.cpp
    src/odst_mixer.cpp
    src/odst_unpack.cpp
    src/odst_byte_order.cpp
    src/odst_title_online.cpp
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
    ${HALO3_DIR}/src/halo3_online.cpp
    ${HALO3_DIR}/src/halo3_online_window.cpp
    ${HALO3_DIR}/src/halo3_update.cpp
    ${HALO3_DIR}/online/network.cpp
    ${HALO3_DIR}/online/sessions.cpp
    ${HALO3_DIR}/online/invites.cpp
    ${HALO3_DIR}/online/host.c
    ${HALO3_DIR}/online/reloaded/online/lan.c
    ${HALO3_DIR}/online/reloaded/online/live.c
)
set_source_files_properties(${HALO3_DIR}/online/host.c ${HALO3_DIR}/online/reloaded/online/lan.c
    ${HALO3_DIR}/online/reloaded/online/live.c PROPERTIES
    COMPILE_OPTIONS "-include;${HALO3_DIR}/online/prelude.h;-Wno-unused-parameter;-Wno-unused-function")
set_source_files_properties(${HALO3_DIR}/src/halo3_online.cpp ${HALO3_DIR}/src/halo3_update.cpp PROPERTIES COMPILE_DEFINITIONS "HALO3_VERSION=\"${ODST_VERSION}\"")
add_executable(odst ${ODST_SOURCES})
# Which game it is to the server of online play.
target_compile_definitions(odst PRIVATE PORT_LIVE_TITLE=4D530877;PORT_LIVE_USER_AGENT=\"halo3-odst/1\")
rexglue_setup_target(odst)

# What Halo 3's sources include by its name: the shader translator's prelude, the settings file and the generated headers.
set(ODST_MADE "${CMAKE_CURRENT_BINARY_DIR}/made")
set(ODST_PRELUDE "${CMAKE_CURRENT_SOURCE_DIR}/../shaders/XenosRecomp/shader_common.glsl")
set(ODST_TOML_FILE "${CMAKE_CURRENT_SOURCE_DIR}/odst.toml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ODST_PRELUDE}" "${ODST_TOML_FILE}")
file(READ "${ODST_PRELUDE}" ODST_PRELUDE_GLSL)
file(CONFIGURE OUTPUT "${ODST_MADE}/halo3_preludio_glsl.h"
     CONTENT "#pragma once\ninline constexpr char kPreludioGlsl[] = R\"preludio(@ODST_PRELUDE_GLSL@)preludio\";\n" @ONLY)
file(READ "${ODST_TOML_FILE}" ODST_TOML)
file(CONFIGURE OUTPUT "${ODST_MADE}/halo3_toml.h"
     CONTENT "#pragma once\ninline constexpr char kHalo3Toml[] = R\"toml(@ODST_TOML@)toml\";\n" @ONLY)
foreach(_module default q10)
    file(CONFIGURE OUTPUT "${ODST_MADE}/generated/${_module}/halo3_pch.h"
         CONTENT "#pragma once\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/generated/${_module}/odst_pch.h\"\n" @ONLY)
endforeach()
target_include_directories(odst PRIVATE "${ODST_MADE}" "${HALO3_DIR}/src" "${REXSDK_DIR}/src")

# The equalizer's library is the same in both games.
if(TARGET odst_Q10)
    target_sources(odst_Q10 PRIVATE ${HALO3_DIR}/src/halo3_equalizer.cpp)
    target_include_directories(odst_Q10 PRIVATE "${ODST_MADE}" "${HALO3_DIR}/src")
endif()

if(REXGLUE_PLATFORM_SWITCH)
    option(ODST_LTO "Link-time optimization of the game's code" OFF)
    if(ODST_LTO)
        foreach(_target odst_recompiled odst)
            if(TARGET ${_target})
                target_compile_options(${_target} PRIVATE -flto -fno-fat-lto-objects)
            endif()
        endforeach()
        target_link_options(odst PRIVATE -flto=2 -flto-partition=balanced)
    endif()
    set(ODST_ICON_ARG)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
        set(ODST_ICON_ARG ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
    endif()
    target_link_libraries(odst PRIVATE jpeg)  # icon.jpg (switch-libjpeg-turbo)
    rexglue_switch_add_nro(odst NAME "Halo 3: ODST" AUTHOR "nx-mod" VERSION "${ODST_VERSION}" ${ODST_ICON_ARG})
endif()
