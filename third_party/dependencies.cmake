# ---------------------------------------------------------------------------
# third_party/dependencies.cmake — managed third-party library registry
#
# Single source of truth for which external libraries Ergo can pull in, pinned
# to exact upstream revisions. The generic fetch engine is cmake/ErgoDependencies
# .cmake; per-library wiring is cmake/deps/<name>.cmake. This file only:
#   1. declares every managed dependency (metadata + pin), and
#   2. opt-in builds the ones whose ERGO_WITH_<NAME> switch is ON.
#
# Header-only libs that are still vendored verbatim under third_party/ (earcut,
# nanosvg, gtest) are NOT managed here — this registry is for fetched, compiled
# dependencies. See spec/setup/third-party-deps.md.
# ---------------------------------------------------------------------------
include_guard(GLOBAL)
include(ErgoDependencies)

# --- Declarations (cheap; nothing is fetched here) -------------------------
ergo_declare_dependency(
    NAME       curl
    GIT_REPOSITORY https://github.com/curl/curl.git
    GIT_TAG    curl-8_19_0
    LICENSE    curl
    HOMEPAGE   https://curl.se
    SUMMARY    "Client-side URL transfer library (HTTP/HTTPS/...)")

# miniaudio has no ERGO_WITH_* switch: the ergo_audio backend selector owns it
# and includes cmake/deps/miniaudio on demand (see CMakeLists.txt, ergo_audio).
ergo_declare_dependency(
    NAME       miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG    9634bedb5b5a2ca38c1ee7108a9358a4e233f14d   # tag 0.11.25
    LICENSE    MIT-0
    HOMEPAGE   https://miniaud.io
    SUMMARY    "Single-header C audio playback/capture library")

# Lorica: header-only boundary checks + the build hardening functions, applied to
# every Ergo target by cmake/ErgoHardening.cmake (not an ERGO_WITH_ switch: it is
# acquired whenever the toolchain is one Lorica supports). LORICA_SOURCE_DIR or
# ERGO_SOURCE_DIR_LORICA selects a local checkout instead of the fetch.
ergo_declare_dependency(
    NAME       lorica
    GIT_REPOSITORY https://github.com/LUDIARS/Lorica.git
    GIT_TAG    5e8281b0e60fa16f814e16eaa620715937e8618d
    LICENSE    "LUDIARS (no license file in the repository)"
    HOMEPAGE   https://github.com/LUDIARS/Lorica
    SUMMARY    "LUDIARS security library: checked boundaries and build hardening (2026-11-11 main)")

# --- Opt-in build switches -------------------------------------------------
# Default OFF: these pull (and, for curl, compile) source from the network, so a
# plain Ergo build stays light and offline-friendly. Turn on the ones a module
# or host actually needs, or flip ERGO_BUILD_THIRDPARTY_SMOKE to verify them.
option(ERGO_WITH_CURL    "Fetch + build the managed libcurl library" OFF)
option(ERGO_BUILD_THIRDPARTY_SMOKE
    "Build the third-party smoke test (forces curl on)" OFF)

if(ERGO_BUILD_THIRDPARTY_SMOKE)
    set(ERGO_WITH_CURL    ON)
endif()

if(ERGO_WITH_CURL)
    include(deps/curl)
endif()

# --- Umbrella interface ----------------------------------------------------
# `ergo_thirdparty` links whichever managed libs are enabled, so a consumer can
# depend on the set without caring which switches are on.
add_library(ergo_thirdparty INTERFACE)
add_library(ergo::thirdparty ALIAS ergo_thirdparty)
if(TARGET CURL::libcurl)
    target_link_libraries(ergo_thirdparty INTERFACE CURL::libcurl)
endif()
