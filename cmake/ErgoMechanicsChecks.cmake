# ErgoMechanicsChecks.cmake — binary-level proof of the mechanics module set (spec/setup/module-sets.md).
#
# ergo_mechanics_add_checks() (ERGO_MODULE_SET=mechanics with ERGO_BUILD_TESTS) adds:
#   ergo_mechanics_probe     an executable linking every mechanics library; it runs fixed ticks headless
#   mechanics_probe          ctest: the probe runs and prints its result line
#   mechanics_runtime_deps   ctest: the probe's imported shared libraries (llvm-objdump -p) name no
#                            graphics / audio / windowing library (tests/mechanics/check_runtime_deps.cmake)
# The CMake-graph check is ergo_module_set_verify() in cmake/ErgoModuleSets.cmake.

function(ergo_mechanics_add_checks)
    if(NOT ERGO_MODULE_SET STREQUAL "mechanics" OR NOT ERGO_BUILD_TESTS)
        return()
    endif()
    set(_libs "")
    foreach(_name IN LISTS ERGO_MECHANICS_MODULES)
        string(TOLOWER "ergo_${_name}" _target)
        if(TARGET ${_target})
            list(APPEND _libs ${_target})
        endif()
    endforeach()
    foreach(_needed ergo_physics2d ergo_health ergo_frame ergo_world_time)
        if(NOT TARGET ${_needed})
            message(STATUS "ergo: mechanics probe skipped (${_needed} is turned off)")
            return()
        endif()
    endforeach()

    add_executable(ergo_mechanics_probe tests/mechanics/mechanics_probe.cpp)
    target_link_libraries(ergo_mechanics_probe PRIVATE ${_libs})
    set_target_properties(ergo_mechanics_probe PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    if(MSVC)
        target_compile_options(ergo_mechanics_probe PRIVATE /utf-8)
    endif()
    add_test(NAME mechanics_probe COMMAND ergo_mechanics_probe)
    set_tests_properties(mechanics_probe PROPERTIES PASS_REGULAR_EXPRESSION "^mechanics_probe ticks=600 ")

    # llvm-objdump reads PE / ELF / Mach-O alike; look next to the (clang) compiler first.
    get_filename_component(_cxx_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(ERGO_LLVM_OBJDUMP NAMES llvm-objdump HINTS "${_cxx_dir}")
    if(NOT ERGO_LLVM_OBJDUMP)
        message(STATUS "ergo: llvm-objdump not found — mechanics_runtime_deps not registered (set ERGO_LLVM_OBJDUMP)")
        return()
    endif()
    add_test(NAME mechanics_runtime_deps
        COMMAND ${CMAKE_COMMAND}
            -DERGO_PROBE=$<TARGET_FILE:ergo_mechanics_probe>
            -DERGO_LLVM_OBJDUMP=${ERGO_LLVM_OBJDUMP}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/mechanics/check_runtime_deps.cmake)
endfunction()
