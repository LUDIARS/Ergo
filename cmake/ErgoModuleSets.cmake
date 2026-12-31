# ErgoModuleSets.cmake — named module sets (spec/setup/module-sets.md).
#
#   ERGO_MODULE_SET = full       every module at its own default (unchanged behaviour)
#                   = mechanics  game-logic modules only: no Pictor / Visus / GPU / audio / network / Studio
#
# A set only changes the DEFAULTS of the ERGO_BUILD_<NAME> switches: a switch that is already defined
# (-D on the command line, a preset, or a host's set() before add_subdirectory) is never overwritten.
# Include it before the option(ERGO_BUILD_...) declarations; they are then no-ops for the switches it set.
# Change the set in a fresh build directory: an existing cache keeps the switches it already holds.
#
# ergo_module_set_verify() (call after every target is defined) proves the mechanics guarantee on the
# CMake graph: no library of the set links a graphics / audio / network target, directly or through
# another target. The binary-level check (the linked executable's imports) is cmake/ErgoMechanicsChecks.cmake.

# A host's normal variable must survive (set(CACHE) would otherwise drop that binding under CMP0126 OLD).
if(NOT DEFINED ERGO_MODULE_SET)
    set(ERGO_MODULE_SET "full" CACHE STRING
        "Module set: full (every module at its own default) / mechanics (game-logic modules only)")
endif()
if(DEFINED CACHE{ERGO_MODULE_SET})
    set_property(CACHE ERGO_MODULE_SET PROPERTY STRINGS full mechanics)
endif()
if(NOT ERGO_MODULE_SET MATCHES "^(full|mechanics)$")
    message(FATAL_ERROR "ergo: ERGO_MODULE_SET='${ERGO_MODULE_SET}' is not one of full / mechanics")
endif()

# The mechanics set. Each name is the <NAME> of ERGO_BUILD_<NAME> and the x of the ergo_<x> target.
set(ERGO_MECHANICS_MODULES
    INPUT FRAME LOG IO WORLD_TIME BLACKBOARD HEALTH SCORE COMBO_COUNTER TIMING_JUDGE
    CHARACTER MATH PHYSICS2D RESOURCE LIVE_REVIEW)

# Companion targets of a mechanics module that link Tela (C++20, drawing) by design. They are not part of the
# mechanics guarantee and ergo_module_set_verify() never checks them, even when they are built in this set
# (EG-LR-7: ergo_live_review and ergo_world_time are; the live review UI / surface / overlay are not).
set(ERGO_MECHANICS_VERIFY_SKIP ergo_live_review_ui ergo_live_review_surface ergo_live_review_overlay)

# Every other switch, turned OFF by default in the mechanics set. Companion switches (PARTICLE_LINK /
# SCENE_LINK / LOG_LIVE) and EXAMPLES are listed too: LOG_LIVE would add a socket to ergo_log's set.
set(ERGO_MECHANICS_EXCLUDED
    PARTICLE GPU_PARTICLE BIND ACTOR CAST SCENE SOUND PROFILE PERF AUDIO UI CUSTOS UI_KIT UI_LAYOUT
    VECTOR RENDER TELA_GRAPH TELA_LAYER RENDER_VIZ GRAPH_LAYOUT PACKAGE_MODEL PACKAGE_SCAN PACKAGE_VIZ
    PACKAGE_MANAGER PACKAGE_CLI PACKAGE_WATCH SHURIKEN_MIGRATOR HTTP STUDIO HOT_RELOAD SCENARIO
    SITUATION SITUATION_STAGE SITUATION_LINK SITUATION_TRACE SITUATION_OBSERVE
    PARTICLE_LINK SCENE_LINK LOG_LIVE EXAMPLES BENCHMARKS DUMMY)

if(ERGO_MODULE_SET STREQUAL "mechanics")
    foreach(_ergo_ms_name IN LISTS ERGO_MECHANICS_MODULES)
        set(_ergo_ms_var "ERGO_BUILD_${_ergo_ms_name}")
        if(NOT DEFINED ${_ergo_ms_var})
            set(${_ergo_ms_var} ON CACHE BOOL "ergo_${_ergo_ms_name} (ERGO_MODULE_SET=mechanics)")
        endif()
    endforeach()
    foreach(_ergo_ms_name IN LISTS ERGO_MECHANICS_EXCLUDED)
        set(_ergo_ms_var "ERGO_BUILD_${_ergo_ms_name}")
        if(NOT DEFINED ${_ergo_ms_var})
            set(${_ergo_ms_var} OFF CACHE BOOL "Off in ERGO_MODULE_SET=mechanics")
        endif()
    endforeach()
    unset(_ergo_ms_name)
    unset(_ergo_ms_var)
    message(STATUS "ergo: module set = mechanics (${ERGO_MECHANICS_MODULES})")
endif()

# Link items no mechanics library may reach. Matched against target / library names on the CMake graph.
set(ERGO_MECHANICS_FORBIDDEN_LINK_REGEX
    "^(pictor.*|Pictor::.*|visus.*|Visus::.*|Vulkan::.*|vulkan.*|glfw.*|Tela::.*|tela.*|FMOD::.*|fmod.*|Sonus::.*|sonus.*|miniaudio.*|CURL::.*|portus.*|ws2_32|ergo_render.*|ergo_audio|ergo_sound|ergo_gpu_particle.*|ergo_particle.*|ergo_studio.*|ergo_common_ws|ergo_custos|ergo_ui.*|ergo_vector|ergo_tela_graph.*)$")

# Collect the link closure of `target` into the variable named by `out_var` (target and plain names).
function(_ergo_module_set_closure target out_var)
    set(_seen "")
    set(_queue "${target}")
    while(_queue)
        list(POP_FRONT _queue _item)
        if(_item IN_LIST _seen)
            continue()
        endif()
        list(APPEND _seen "${_item}")
        if(NOT TARGET "${_item}")
            continue()
        endif()
        get_target_property(_aliased "${_item}" ALIASED_TARGET)
        if(_aliased)
            list(APPEND _queue "${_aliased}")
            continue()
        endif()
        set(_links "")
        get_target_property(_type "${_item}" TYPE)
        if(NOT _type STREQUAL "INTERFACE_LIBRARY")
            get_target_property(_direct "${_item}" LINK_LIBRARIES)
            if(_direct)
                list(APPEND _links ${_direct})
            endif()
        endif()
        get_target_property(_iface "${_item}" INTERFACE_LINK_LIBRARIES)
        if(_iface)
            list(APPEND _links ${_iface})
        endif()
        foreach(_l IN LISTS _links)
            # $<LINK_ONLY:x> carries a real dependency; other generator expressions are skipped.
            if(_l MATCHES "^\\$<LINK_ONLY:([^>]+)>$")
                set(_l "${CMAKE_MATCH_1}")
            elseif(_l MATCHES "^\\$<")
                continue()
            endif()
            list(APPEND _queue "${_l}")
        endforeach()
    endwhile()
    list(REMOVE_ITEM _seen "${target}")
    set(${out_var} "${_seen}" PARENT_SCOPE)
endfunction()

# Fail the configure when a mechanics library reaches a forbidden link item (all findings in one message).
function(ergo_module_set_verify)
    if(NOT ERGO_MODULE_SET STREQUAL "mechanics")
        return()
    endif()
    set(_problems "")
    set(_checked 0)
    foreach(_name IN LISTS ERGO_MECHANICS_MODULES)
        string(TOLOWER "ergo_${_name}" _target)
        if(NOT TARGET ${_target} OR _target IN_LIST ERGO_MECHANICS_VERIFY_SKIP)
            continue()
        endif()
        math(EXPR _checked "${_checked} + 1")
        _ergo_module_set_closure(${_target} _closure)
        foreach(_dep IN LISTS _closure)
            if(_dep MATCHES "${ERGO_MECHANICS_FORBIDDEN_LINK_REGEX}")
                list(APPEND _problems "  ${_target} -> ${_dep}")
            endif()
        endforeach()
    endforeach()
    if(_problems)
        list(JOIN _problems "\n" _text)
        message(FATAL_ERROR
            "ergo: ERGO_MODULE_SET=mechanics, but these libraries reach graphics / audio / network targets:\n"
            "${_text}\nSee spec/setup/module-sets.md. No silent fallback.")
    endif()
    message(STATUS "ergo: mechanics link closure checked on ${_checked} librar(ies): no graphics / audio / network target")
endfunction()
