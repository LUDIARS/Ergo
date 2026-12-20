# check_runtime_deps.cmake — the mechanics probe imports no graphics / audio / windowing shared library.
#   cmake -DERGO_PROBE=<exe> -DERGO_LLVM_OBJDUMP=<llvm-objdump> -P tests/mechanics/check_runtime_deps.cmake
# Reads the import list with `llvm-objdump -p`: "DLL Name: x" (PE), "NEEDED x" (ELF), "name x" of
# LC_LOAD_DYLIB (Mach-O). Fails when one matches the forbidden list, or when no import is found at all
# (an unreadable binary must not pass as clean).
cmake_minimum_required(VERSION 3.20)

foreach(_v ERGO_PROBE ERGO_LLVM_OBJDUMP)
    if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
        message(FATAL_ERROR "check_runtime_deps: -D${_v}=... is required")
    endif()
endforeach()
if(NOT EXISTS "${ERGO_PROBE}")
    message(FATAL_ERROR "check_runtime_deps: ${ERGO_PROBE} does not exist (build ergo_mechanics_probe first)")
endif()

execute_process(COMMAND "${ERGO_LLVM_OBJDUMP}" -p "${ERGO_PROBE}"
    OUTPUT_VARIABLE _dump ERROR_VARIABLE _err RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "check_runtime_deps: llvm-objdump failed (${_rc}): ${_err}")
endif()

string(REGEX MATCHALL "(DLL Name: [^\r\n]+|NEEDED[ \t]+[^\r\n]+|[ \t]name [^\r\n]+\\.dylib)" _rows "${_dump}")
set(_imports "")
foreach(_r IN LISTS _rows)
    string(REGEX REPLACE "^(DLL Name:|NEEDED|[ \t]name)[ \t]*" "" _name "${_r}")
    string(REGEX REPLACE " \\(offset [0-9]+\\)$" "" _name "${_name}")
    string(STRIP "${_name}" _name)
    string(TOLOWER "${_name}" _name)
    list(APPEND _imports "${_name}")
endforeach()
list(REMOVE_DUPLICATES _imports)
if(NOT _imports)
    message(FATAL_ERROR "check_runtime_deps: no imported library found in ${ERGO_PROBE} (unreadable output?)")
endif()

# Graphics (Pictor / Visus / Vulkan / D3D / GL / Metal), windowing, audio (FMOD / Sonus / OS audio).
set(_forbidden "(pictor|visus|vulkan|moltenvk|d3d[0-9]|dxgi|opengl|libgl|libegl|glfw|sdl|x11|xcb|wayland|metal|appkit|uikit|fmod|sonus|miniaudio|xaudio|dsound|winmm|mmdevapi|audioses|asound|pulse|coreaudio|audiotoolbox|avfoundation)")
set(_hits "")
foreach(_i IN LISTS _imports)
    if(_i MATCHES "${_forbidden}")
        list(APPEND _hits "${_i}")
    endif()
endforeach()

list(JOIN _imports ", " _all)
message(STATUS "mechanics probe imports (${ERGO_PROBE}): ${_all}")
if(_hits)
    list(JOIN _hits ", " _bad)
    message(FATAL_ERROR "check_runtime_deps: the mechanics probe imports graphics / audio / windowing libraries: ${_bad}")
endif()
message(STATUS "check_runtime_deps: OK (0 graphics / audio / windowing imports)")
