# Sonus (LUDIARS/Sonus, C++20 game sound runtime) as a subproject of Ergo.
#
# Sonus is never bundled or fetched: the host points ERGO_SONUS_DIR at a Sonus
# source checkout and Ergo takes it in with add_subdirectory (Sonus
# spec/interface/CONTRACTS.md D-100 / D-101). Used by
#   - ergo_audio's Sonus backend (ERGO_AUDIO_BACKEND=sonus)       -> Sonus::sonus (C API, C++17 friendly)
#   - Ergo Studio's sonus plugin (when Sonus is in the build)     -> Sonus::tool_core (C++20)
#
# Only called when Sonus is wanted, so a build without Sonus keeps Ergo's own
# minimum CMake version (3.20) and toolchains. Every requirement is checked
# here and fails the configure with a message that says what to change; there
# is no silent fallback to another backend.
#
# Sonus applies its warnings, -Werror, -fno-exceptions / -fno-rtti and C++20 to
# its own targets only (snd_apply_options), so Ergo must not put warnings on the
# whole directory (none today): warnings stay per target.

set(ERGO_SONUS_MIN_CMAKE 3.24)

# Emscripten (browser) builds: Sonus runs its audio, worker and IO threads as pthreads
# and its Web Audio output is a Wasm Audio Worklet, so every object of the program must
# be compiled with -pthread (shared memory). Ergo cannot add that to the host's own
# objects, so it is required in CMAKE_CXX_FLAGS (e.g. `emcmake cmake ... -DCMAKE_CXX_FLAGS=-pthread`).
# The page must also be served cross-origin isolated (COOP same-origin + COEP
# require-corp) for SharedArrayBuffer; that is the web server's job (spec/module/audio_sonus.md).
function(ergo_sonus_check_emscripten)
    set(_flags " ${CMAKE_CXX_FLAGS} ")
    if(NOT _flags MATCHES " -pthread " AND NOT _flags MATCHES " -sUSE_PTHREADS(=1)? ")
        message(FATAL_ERROR "ergo: Sonus in an Emscripten build needs every object compiled with -pthread "
            "(Sonus runs on threads and its Web Audio output shares wasm memory with the audio worklet). "
            "Configure with -DCMAKE_CXX_FLAGS=-pthread (and -DCMAKE_C_FLAGS=-pthread for C sources).")
    endif()
endfunction()

# ergo_sonus_add(TOOL_CORE <ON|OFF>)
#   Adds Sonus once. TOOL_CORE ON also builds Sonus::tool_core (the Studio plugin).
#   Sets ERGO_SONUS_LIVELINK (parent scope) to whether Sonus compiles its live link, and
#   ERGO_SONUS_WEB_AUDIO_INCLUDE to Sonus' platform include directory when it has the
#   Web Audio output (D-220), else "". Emscripten builds require both D-220 and -pthread.
function(ergo_sonus_add)
    cmake_parse_arguments(A "" "TOOL_CORE" "" ${ARGN})
    if(TARGET Sonus::sonus)
        message(FATAL_ERROR "ergo: Sonus was already added to this build (ergo_sonus_add called twice, "
            "or the host added Sonus itself). Let Ergo add it through ERGO_SONUS_DIR only.")
    endif()
    if(CMAKE_VERSION VERSION_LESS ${ERGO_SONUS_MIN_CMAKE})
        message(FATAL_ERROR "ergo: Sonus needs CMake ${ERGO_SONUS_MIN_CMAKE} or newer (this is ${CMAKE_VERSION}). "
            "Use a newer CMake, or build without Sonus (ERGO_AUDIO_BACKEND=auto/fmod/dummy and ERGO_WITH_SONUS=OFF).")
    endif()
    if(NOT ERGO_SONUS_DIR)
        message(FATAL_ERROR "ergo: Sonus is requested but ERGO_SONUS_DIR is not set. "
            "Pass -DERGO_SONUS_DIR=<path to a Sonus source checkout> (Ergo never fetches or bundles Sonus).")
    endif()
    get_filename_component(_dir "${ERGO_SONUS_DIR}" ABSOLUTE)
    if(NOT EXISTS "${_dir}/CMakeLists.txt")
        message(FATAL_ERROR "ergo: ERGO_SONUS_DIR='${ERGO_SONUS_DIR}' has no CMakeLists.txt (not a Sonus checkout).")
    endif()
    file(STRINGS "${_dir}/CMakeLists.txt" _project REGEX "^project\\(sonus")
    if(NOT _project)
        message(FATAL_ERROR "ergo: ERGO_SONUS_DIR='${ERGO_SONUS_DIR}' is not the Sonus project "
            "(its CMakeLists.txt does not declare project(sonus ...)).")
    endif()

    # cl / clang-cl need a Sonus with the Windows (MSVC) support: its option file
    # then has MSVC flags. An older Sonus uses GCC-style flags only.
    if(MSVC)
        set(_options "${_dir}/cmake/SonusOptions.cmake")
        set(_msvc_options "")
        if(EXISTS "${_options}")
            file(STRINGS "${_options}" _msvc_options REGEX "^if\\(MSVC\\)")
        endif()
        if(NOT _msvc_options)
            message(FATAL_ERROR "ergo: the Sonus at '${_dir}' does not build with MSVC-compatible compilers "
                "(cl / clang-cl): its cmake/SonusOptions.cmake has no MSVC settings. Use a Sonus with the "
                "Windows (MSVC) support, use gcc / clang / MinGW, or build without Sonus "
                "(ERGO_AUDIO_BACKEND=auto/fmod/dummy and ERGO_WITH_SONUS=OFF).")
        endif()
    endif()

    # Web Audio output (Sonus CONTRACTS.md D-220): snd/platform/web_audio.hpp. Its
    # ResumeWebAudio() is a no-op outside Emscripten, so native builds use it too when present.
    set(_web_include "${_dir}/platform/include")
    if(EXISTS "${_web_include}/snd/platform/web_audio.hpp")
        set(ERGO_SONUS_WEB_AUDIO_INCLUDE "${_web_include}" PARENT_SCOPE)
    else()
        set(ERGO_SONUS_WEB_AUDIO_INCLUDE "" PARENT_SCOPE)
        if(EMSCRIPTEN)
            message(FATAL_ERROR "ergo: the Sonus at '${_dir}' has no Web Audio output "
                "(platform/include/snd/platform/web_audio.hpp, CONTRACTS.md D-220), so an Emscripten "
                "build would have no sound device. Use a Sonus with D-220.")
        endif()
    endif()
    if(EMSCRIPTEN)
        ergo_sonus_check_emscripten()
    endif()

    # Sonus' own options are cache options; a normal variable set here wins (CMP0077,
    # Sonus requires 3.24) and stays in this function's scope.
    set(SND_BUILD_TOOL_CORE ${A_TOOL_CORE})
    add_subdirectory("${_dir}" "${CMAKE_BINARY_DIR}/_sonus" EXCLUDE_FROM_ALL)

    foreach(_t Sonus::sonus)
        if(NOT TARGET ${_t})
            message(FATAL_ERROR "ergo: the Sonus at '${_dir}' has no ${_t} target. "
                "Ergo needs a Sonus with CONTRACTS.md D-100 (subproject embedding).")
        endif()
    endforeach()
    if(A_TOOL_CORE AND NOT TARGET Sonus::tool_core)
        message(FATAL_ERROR "ergo: the Sonus at '${_dir}' has no Sonus::tool_core target. "
            "The Studio sonus plugin needs a Sonus with CONTRACTS.md D-101 (SND_BUILD_TOOL_CORE).")
    endif()
    # Whether the runtime has a live link (Sonus option SND_LIVELINK, default ON).
    if(DEFINED SND_LIVELINK)
        set(_ll ${SND_LIVELINK})
    else()
        set(_ll ON)
    endif()
    set(ERGO_SONUS_LIVELINK ${_ll} PARENT_SCOPE)
    message(STATUS "ergo: Sonus from ${_dir} (tool core: ${A_TOOL_CORE}, live link: ${_ll})")
endfunction()
