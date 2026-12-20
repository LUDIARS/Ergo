# ---------------------------------------------------------------------------
# cmake/ErgoHotModule.cmake — build a hot-reloadable game logic module (spec/module/hot_reload.md).
#
#   ergo_add_hot_module(<target> SOURCES <src>... [OUTPUT_DIRECTORY <dir>])
#
# Makes <target> a MODULE library named <target>.dll / <target>.so (no "lib" prefix) that sees only
# Ergo's public headers and exports nothing but ERGO_HOT_EXPORT symbols (hidden visibility). The module
# talks to the host through ergo/hot_reload/ergo_hot_api.h alone.
#
# At the end of the configure, every hot module's link libraries are checked: an ergo_* target is
# refused. Ergo's static libraries keep process state (singletons such as world_time::Engine::instance());
# linked into a module they would exist twice, once in the host and once per loaded generation, and a
# reload would silently reset them. Engine services reach the module through ErgoHostApi instead.
# ---------------------------------------------------------------------------
include_guard(GLOBAL)

set(_ERGO_HOT_MODULE_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/../include")
get_filename_component(_ERGO_HOT_MODULE_INCLUDE_DIR "${_ERGO_HOT_MODULE_INCLUDE_DIR}" ABSOLUTE)

function(ergo_add_hot_module target)
    cmake_parse_arguments(PARSE_ARGV 1 _hm "" "OUTPUT_DIRECTORY" "SOURCES")
    if(NOT _hm_SOURCES)
        message(FATAL_ERROR "ergo_add_hot_module(${target}): SOURCES is required")
    endif()
    if(_hm_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ergo_add_hot_module(${target}): unknown arguments ${_hm_UNPARSED_ARGUMENTS}")
    endif()

    add_library(${target} MODULE ${_hm_SOURCES})
    target_include_directories(${target} PRIVATE "${_ERGO_HOT_MODULE_INCLUDE_DIR}")
    set_target_properties(${target} PROPERTIES
        PREFIX ""
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    if(_hm_OUTPUT_DIRECTORY)
        set_target_properties(${target} PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "${_hm_OUTPUT_DIRECTORY}"
            RUNTIME_OUTPUT_DIRECTORY "${_hm_OUTPUT_DIRECTORY}")
    endif()

    set_property(GLOBAL APPEND PROPERTY ERGO_HOT_MODULES ${target})
    get_property(_scheduled GLOBAL PROPERTY _ERGO_HOT_MODULE_CHECK_SCHEDULED)
    if(NOT _scheduled)
        set_property(GLOBAL PROPERTY _ERGO_HOT_MODULE_CHECK_SCHEDULED TRUE)
        # The top directory is the last to finish, so links added anywhere after this call are seen.
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _ergo_hot_module_check_links)
    endif()
endfunction()

# The ergo_* items of a link list ($<LINK_ONLY:...> unwrapped; namespaced Ergo:: names count too).
function(_ergo_hot_module_ergo_links out)
    set(_hits "")
    foreach(_item IN LISTS ARGN)
        string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" _item "${_item}")
        if(_item MATCHES "^(Ergo::|ergo::)?ergo_[A-Za-z0-9_]+$")
            list(APPEND _hits "${_item}")
        endif()
    endforeach()
    set(${out} "${_hits}" PARENT_SCOPE)
endfunction()

function(_ergo_hot_module_check_links)
    get_property(_modules GLOBAL PROPERTY ERGO_HOT_MODULES)
    set(_problems "")
    foreach(_m IN LISTS _modules)
        get_target_property(_links ${_m} LINK_LIBRARIES)
        if(NOT _links)
            continue()
        endif()
        _ergo_hot_module_ergo_links(_hits ${_links})
        if(_hits)
            string(REPLACE ";" ", " _hs "${_hits}")
            string(APPEND _problems "\n  ${_m} links ${_hs}")
        endif()
    endforeach()
    if(_problems)
        message(FATAL_ERROR "ergo_add_hot_module: a hot module must not link Ergo's libraries "
            "(their process state would exist once per loaded generation):${_problems}\n"
            "Reach engine services through ErgoHostApi (ergo/hot_reload/ergo_hot_api.h) instead.")
    endif()
    list(LENGTH _modules _n)
    message(STATUS "ergo_hot_reload: ${_n} hot module(s), none links an ergo_* library")
endfunction()
