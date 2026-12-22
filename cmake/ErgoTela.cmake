# ---------------------------------------------------------------------------
# ErgoTela.cmake — Tela for the targets that draw with it (Ergo Studio's UI,
# ergo_live_review_ui / _surface). spec/feature/tool/shell.md,
# spec/feature/module/live_review.md.
#
# ergo_add_tela() is idempotent: the first caller adds Tela, later callers see
# the same targets. Where Tela comes from, in order:
#   1. Tela::Core already exists (the package hub, ERGO_PACKAGES=tela):
#      headless — Core / Raster / Web, no Tela::Pictor, no Tela::Gpu.
#   2. ERGO_TELA_SOURCE_DIR = a Tela checkout, added with add_subdirectory.
#   3. ergo_add_tela(SIBLING): the Tela checkout next to this source tree
#      (<source>/../Tela) when it exists. ERGO_BUILD_LIVE_REVIEW asks for it.
# None of these = no Tela: the callers skip their Tela targets and the
# configure goes on.
#
# Tela is C++20 (its public headers use defaulted comparisons and designated
# initializers), Ergo is C++17: only the targets that include Tela headers are
# C++20, through Tela's own PUBLIC cxx_std_20.
#
# Pictor: Tela's Pictor adapters take Pictor as a file (find_path /
# find_library), not as the `pictor` target this build makes, so when the
# `pictor` target exists its archive is put in a known directory (the same for
# every configuration) and handed to Tela as that file, built before Tela's
# Pictor targets. That gives Tela::Pictor (the CPU painter, PictorSurface) and,
# with glfw and Vulkan as well, Tela::Gpu.
#
# Sets in the caller's scope:
#   ERGO_TELA_WEB_JS     path of Tela's web/tela.js ("" = none)
#   ERGO_TELA_ORIGIN     package / checkout / sibling / none
# ---------------------------------------------------------------------------
set(ERGO_TELA_SOURCE_DIR "" CACHE PATH "Tela checkout (empty = the package hub's Tela, the sibling ../Tela for live review, or none)")

function(ergo_add_tela)
    cmake_parse_arguments(ARG "SIBLING" "" "" ${ARGN})
    get_property(_done GLOBAL PROPERTY ERGO_TELA_ORIGIN SET)
    if(_done)
        get_property(_origin GLOBAL PROPERTY ERGO_TELA_ORIGIN)
        get_property(_web GLOBAL PROPERTY ERGO_TELA_WEB_JS)
        if(_origin STREQUAL "none" AND ARG_SIBLING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Tela/CMakeLists.txt")
            # An earlier caller found no Tela and did not look next door; this one may.
        else()
            set(ERGO_TELA_ORIGIN "${_origin}" PARENT_SCOPE)
            set(ERGO_TELA_WEB_JS "${_web}" PARENT_SCOPE)
            return()
        endif()
    endif()

    if(TARGET Tela::Core)
        get_target_property(_tela_src tela_core SOURCE_DIR)
        set(_web "")
        if(TARGET Tela::Web AND EXISTS "${_tela_src}/web/tela.js")
            set(_web "${_tela_src}/web/tela.js")
        endif()
        message(STATUS "ergo: Tela from the package hub (${_tela_src}), headless (no Tela::Pictor / Tela::Gpu)")
        set_property(GLOBAL PROPERTY ERGO_TELA_ORIGIN "package")
        set_property(GLOBAL PROPERTY ERGO_TELA_WEB_JS "${_web}")
        set(ERGO_TELA_ORIGIN "package" PARENT_SCOPE)
        set(ERGO_TELA_WEB_JS "${_web}" PARENT_SCOPE)
        return()
    endif()

    set(_dir "${ERGO_TELA_SOURCE_DIR}")
    set(_origin "checkout")
    if(NOT _dir AND ARG_SIBLING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Tela/CMakeLists.txt")
        get_filename_component(_dir "${CMAKE_CURRENT_SOURCE_DIR}/../Tela" ABSOLUTE)
        set(_origin "sibling")
    endif()
    if(NOT _dir)
        message(STATUS "ergo: no Tela (ERGO_TELA_SOURCE_DIR not set, no package hub Tela)")
        set_property(GLOBAL PROPERTY ERGO_TELA_ORIGIN "none")
        set_property(GLOBAL PROPERTY ERGO_TELA_WEB_JS "")
        set(ERGO_TELA_ORIGIN "none" PARENT_SCOPE)
        set(ERGO_TELA_WEB_JS "" PARENT_SCOPE)
        return()
    endif()
    if(NOT EXISTS "${_dir}/CMakeLists.txt" OR NOT EXISTS "${_dir}/web/tela.js")
        message(FATAL_ERROR "ERGO_TELA_SOURCE_DIR=${_dir} is not a Tela checkout (CMakeLists.txt, web/tela.js)")
    endif()

    set(_pictor OFF)
    set(_gpu OFF)
    if(TARGET pictor)
        set(_pictor ON)
        if(TARGET glfw)
            find_package(Vulkan QUIET)
            if(Vulkan_FOUND)
                set(_gpu ON)
            endif()
        endif()
    endif()

    set(TELA_BUILD_WINDOWS OFF CACHE BOOL "" FORCE)
    set(TELA_BUILD_MACOS OFF CACHE BOOL "" FORCE)
    set(TELA_BUILD_PICTOR ${_pictor} CACHE BOOL "" FORCE)
    set(TELA_BUILD_GPU ${_gpu} CACHE BOOL "" FORCE)
    if(_pictor)
        get_target_property(_pictor_src pictor SOURCE_DIR)
        get_target_property(_pictor_name pictor OUTPUT_NAME)
        if(NOT _pictor_name)
            set(_pictor_name pictor)
        endif()
        set(_lib_dir "${CMAKE_BINARY_DIR}/_tela_pictor")
        # One directory for every configuration: Tela's imported Pictor has one location (the
        # configuration built last is the one there).
        set_target_properties(pictor PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${_lib_dir}")
        foreach(_cfg ${CMAKE_CONFIGURATION_TYPES} ${CMAKE_BUILD_TYPE})
            string(TOUPPER "${_cfg}" _up)
            set_target_properties(pictor PROPERTIES ARCHIVE_OUTPUT_DIRECTORY_${_up} "${_lib_dir}")
        endforeach()
        set(_file "${CMAKE_STATIC_LIBRARY_PREFIX}${_pictor_name}${CMAKE_STATIC_LIBRARY_SUFFIX}")
        set(TELA_PICTOR_INCLUDE_DIR "${_pictor_src}/include" CACHE PATH "" FORCE)
        set(TELA_PICTOR_LIBRARY "${_lib_dir}/${_file}" CACHE FILEPATH "" FORCE)
    endif()
    if(_gpu)
        # Only Tela's GLFW check host uses these; the name resolves to this build's glfw target.
        get_target_property(_glfw_src glfw SOURCE_DIR)
        set(TELA_GLFW_INCLUDE_DIR "${_glfw_src}/include" CACHE PATH "" FORCE)
        set(TELA_GLFW_LIBRARY glfw CACHE STRING "" FORCE)
    endif()

    set(_testing ${BUILD_TESTING})
    set(BUILD_TESTING OFF)   # Tela's own tests run in Tela
    add_subdirectory("${_dir}" "${CMAKE_BINARY_DIR}/_tela" EXCLUDE_FROM_ALL)
    set(BUILD_TESTING ${_testing})

    if(_pictor AND TARGET tela_pictor)
        add_dependencies(tela_pictor pictor)
    endif()
    if(_gpu AND TARGET tela_gpu)
        add_dependencies(tela_gpu pictor)
        message(STATUS "ergo: Tela from ${_dir} (${_origin}) with Tela::Pictor and the GPU backend (Tela::Gpu)")
    elseif(_pictor)
        message(STATUS "ergo: Tela from ${_dir} (${_origin}) with Tela::Pictor, no GPU backend (needs glfw + Vulkan)")
    else()
        message(STATUS "ergo: Tela from ${_dir} (${_origin}), no Tela::Pictor / Tela::Gpu (needs the pictor target)")
    endif()
    set_property(GLOBAL PROPERTY ERGO_TELA_ORIGIN "${_origin}")
    set_property(GLOBAL PROPERTY ERGO_TELA_WEB_JS "${_dir}/web/tela.js")
    set(ERGO_TELA_ORIGIN "${_origin}" PARENT_SCOPE)
    set(ERGO_TELA_WEB_JS "${_dir}/web/tela.js" PARENT_SCOPE)
endfunction()
