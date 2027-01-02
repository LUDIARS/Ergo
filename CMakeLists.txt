cmake_minimum_required(VERSION 3.20)
project(Ergo LANGUAGES CXX)

# Ergo itself, or a host's add_subdirectory / FetchContent / ergo_pkg bootstrap?
# (PROJECT_IS_TOP_LEVEL needs CMake 3.21.) Picks the subproject defaults below.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_ergo_top ON)
else()
    set(_ergo_top OFF)
endif()

# compile_commands.json for test_lorica_compile_commands (cmake/ErgoHardeningChecks.cmake).
# Top level only: a host decides for its own build.
if(_ergo_top)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Top-level options. Hosts can flip per-module knobs as needed.
# ---------------------------------------------------------------------------
option(ERGO_BUILD_TESTS       "Build module tests (default: only when Ergo is the top-level project)" ${_ergo_top})
option(ERGO_BUILD_DUMMY       "Build dummy plug libraries"     OFF)
option(ERGO_BUILD_BENCHMARKS  "Build micro-benchmark executables (opt-in)" OFF)
# AIFormat RULE_CODE_CPP §C4 の baseline (cmake/LudiarsCxxBaseline.cmake、 AIFormat/cpp の同期コピー)。
# baseline は C++20 を下限にするため、 C++17 の Ergo とホストを移行するまで既定 OFF。
# ON にすると ergo_ target の baseline 未リンク等を configure の最後に WARNING で一覧する。
option(ERGO_CXX_BASELINE      "Include LudiarsCxxBaseline and report ergo_ targets against it (RULE_CODE_CPP §C4)" OFF)
if(ERGO_CXX_BASELINE)
    include(cmake/LudiarsCxxBaseline.cmake)
endif()

# Named module sets (ERGO_MODULE_SET = full / mechanics). Sets only the defaults of the
# ERGO_BUILD_<NAME> switches below, so it must come before them. spec/setup/module-sets.md
include(cmake/ErgoModuleSets.cmake)

option(ERGO_BUILD_INPUT       "Build ergo_input"        ON)
option(ERGO_BUILD_PARTICLE     "Build ergo_particle"     ON)
option(ERGO_BUILD_GPU_PARTICLE "Build ergo_gpu_particle" ON)
option(ERGO_BUILD_BIND         "Build ergo_bind"         ON)
option(ERGO_BUILD_ACTOR        "Build ergo_actor"        ON)
option(ERGO_BUILD_SOUND        "Build ergo_sound"        ON)
option(ERGO_BUILD_FRAME        "Build ergo_frame"        ON)
option(ERGO_BUILD_PROFILE      "Build ergo_profile (performance timeline)" ON)
option(ERGO_BUILD_PERF         "Build ergo_perf (frame statistics, quality governor, spec estimate)" ON)
option(ERGO_BUILD_LOG          "Build ergo_log"          ON)
option(ERGO_BUILD_IO           "Build ergo_io"           ON)
option(ERGO_BUILD_AUDIO        "Build ergo_audio"        ON)
option(ERGO_BUILD_WORLD_TIME   "Build ergo_world_time"   ON)
option(ERGO_BUILD_BLACKBOARD   "Build ergo_blackboard"   ON)
option(ERGO_BUILD_UI           "Build ergo_ui (SVG raster + 9-slice)" ON)
option(ERGO_BUILD_CUSTOS       "Build ergo_custos (Custos remote-test bridge)" ON)
option(ERGO_BUILD_HEALTH       "Build ergo_health"        ON)
option(ERGO_BUILD_SCORE        "Build ergo_score"         ON)
option(ERGO_BUILD_COMBO_COUNTER "Build ergo_combo_counter" ON)
option(ERGO_BUILD_TIMING_JUDGE "Build ergo_timing_judge"  ON)
option(ERGO_BUILD_UI_KIT       "Build ergo_ui_kit (retained-mode UI framework)" ON)
option(ERGO_BUILD_STUDIO       "Build Ergo Studio libraries (the app itself also needs Pictor + Vulkan)" ON)
option(ERGO_BUILD_UI_LAYOUT    "Build ergo_ui_layout (data-driven UI layout runtime)" ON)
option(ERGO_BUILD_SHURIKEN_MIGRATOR "Build ergo_shuriken_migrator (Unity Shuriken → ergo_particle migrator + CLI)" ON)
option(ERGO_BUILD_RENDER       "Build ergo_render (Pictor 横断オーケストレーション層)" ON)
# 実描画経路 (Pictor + Vulkan) を確保できない構成を構成エラーにする。
# Android / iOS は ErgoRenderBackend.cmake が常に必須扱いにするため、
# このオプションはデスクトップ構成を厳格化するためのもの。
option(ERGO_RENDER_REQUIRE_REAL "ergo_render: 実描画経路を確保できない構成を構成エラーにする" OFF)
option(ERGO_BUILD_VECTOR       "Build ergo_vector (SVG path mesh + extrude + animation)" ON)
option(ERGO_BUILD_TELA_GRAPH   "Build ergo_tela_graph (Ergo 可視化の共通出口: Tela 関係図)" ON)
option(ERGO_BUILD_FIGURE       "Build ergo_figure (見た目ごと書き出したモデル .ergofig を読んで描く。 描く側は Pictor + Vulkan があるときだけ)" ON)
option(ERGO_BUILD_TELA_LAYER   "Build ergo_tela_layer (Tela の GPU 描画を ergo_render のレイヤーにする。Tela::Gpu・Pictor・GLFW が要る)" ON)
option(ERGO_BUILD_RENDER_VIZ   "Build ergo_render_viz (Pictor 描画パイプラインの Tela 可視化)" ON)
option(ERGO_BUILD_GRAPH_LAYOUT  "Build ergo_graph_layout (抽象グラフの層別配置 → Tela 関係図)" ON)
option(ERGO_BUILD_PACKAGE_MODEL "Build ergo_package_model (resolved.json / CMake File API リーダ)" ON)
option(ERGO_BUILD_PACKAGE_SCAN  "Build ergo_package_scan (観測対象のチェックアウト → 根拠付きの使用関係)" ON)
option(ERGO_BUILD_PACKAGE_VIZ   "Build ergo_package_viz (パッケージ版一覧 / ターゲットのリンク図 / 使用関係図 + CLI)" ON)
option(ERGO_BUILD_PACKAGE_MANAGER "Build ergo_package_manager (ホスト宣言の読み取り・検査・漏れ検査)" ON)
option(ERGO_BUILD_PACKAGE_CLI   "Build the ergo_pkg CLI (init / list / doctor / fetch / add / remove / update / status、 outdated / watch は ERGO_BUILD_PACKAGE_WATCH。 ergo_package_manager が要る)" ON)
option(ERGO_BUILD_PACKAGE_WATCH "Build ergo_package_watch (更新の検知 + ergo_pkg outdated / watch)" ON)
option(ERGO_BUILD_CAST         "Build ergo_cast (Actor bundling Scene; render-independent)" ON)
option(ERGO_BUILD_SCENE        "Build ergo_scene (serializable look-dev Scene document)" ON)
option(ERGO_BUILD_CHARACTER    "Build ergo_character (TCC-style character controller)" ON)
option(ERGO_BUILD_MATH         "Build ergo_math (C++20 generic math: vec/mat/batch/pool)" ON)
option(ERGO_BUILD_PHYSICS2D    "Build ergo_physics2d (2D rigid body, Box2D-like)" ON)
option(ERGO_BUILD_RESOURCE     "Build ergo_resource (tag-driven resource selection & loading)" ON)
option(ERGO_BUILD_SITUATION    "Build ergo_situation (situation definitions: conditions, layered selection, key blending)" ON)
# ergo_http needs the managed libcurl, which is a fetched/opt-in dependency, so
# this module is OFF by default (keeps the plain build offline + light).
option(ERGO_BUILD_HTTP         "Build ergo_http (libcurl-backed HTTP client; forces ERGO_WITH_CURL)" OFF)
if(ERGO_BUILD_HTTP)
    set(ERGO_WITH_CURL ON)  # ergo_http consumes CURL::libcurl (see third_party/dependencies.cmake)
endif()
# ergo_hot_reload loads game logic modules (shared libraries) at run time, a development-time feature:
# opt-in, so the standard build never contains a dynamic loader (spec/module/hot_reload.md).
option(ERGO_BUILD_HOT_RELOAD   "Build ergo_hot_reload (game logic module swap at a tick boundary + live config; opt-in)" OFF)
# ergo_scenario records play as ergo-scenario-v1 and replays it to find the first cross-module event diff,
# a development-time feature: opt-in (spec/module/scenario.md).
option(ERGO_BUILD_SCENARIO     "Build ergo_scenario (scenario record / replay verification; opt-in)" OFF)
# ergo_live_review pauses the app, takes red-pen annotations and submits them to Praeforma, a development-time
# feature: opt-in (spec/feature/module/live_review.md). ERGO_MODULE_SET=mechanics turns it on.
option(ERGO_BUILD_LIVE_REVIEW  "Build ergo_live_review (live review core + C bridge; opt-in)" OFF)
# Per-module knobs (passed through to module sections below)
option(ERGO_PARTICLE_HAS_RENDERER        "ergo_particle: build Vulkan billboard renderer (requires pictor + Vulkan)" OFF)
option(ERGO_GPU_PARTICLE_COMPILE_SHADERS "ergo_gpu_particle: bake GLSL compute shaders to SPIR-V via glslc" ON)

# ergo_audio backend selector. "auto" probes for FMOD via the bundled
# FindFMOD.cmake and falls back to dummy; "dummy" forces no-op; "fmod"
# hard-requires the SDK and errors if not found; "sonus" uses LUDIARS Sonus
# from ERGO_SONUS_DIR (never auto-selected; see cmake/ErgoSonus.cmake);
# "miniaudio" fetches miniaudio (pinned, third_party/dependencies.cmake) and
# plays through it without any SDK (never auto-selected either).
set(ERGO_AUDIO_BACKEND "auto" CACHE STRING "ergo_audio backend: auto / fmod / dummy / sonus / miniaudio")
set_property(CACHE ERGO_AUDIO_BACKEND PROPERTY STRINGS auto fmod dummy sonus miniaudio)
if(NOT ERGO_AUDIO_BACKEND MATCHES "^(auto|fmod|dummy|sonus|miniaudio)$")
    message(FATAL_ERROR "ergo_audio: ERGO_AUDIO_BACKEND='${ERGO_AUDIO_BACKEND}' is not one of auto / fmod / dummy / sonus / miniaudio")
endif()
# Sonus (C++20 sound runtime) as a subproject: the ergo_audio backend above, and/or
# Ergo Studio's sonus plugin. Only a build that asks for it needs Sonus, CMake 3.24
# and gcc / clang / MinGW; every other build is unchanged.
set(ERGO_SONUS_DIR "" CACHE PATH "Sonus source checkout taken in with add_subdirectory (never fetched or bundled)")
option(ERGO_WITH_SONUS "Add Sonus (ERGO_SONUS_DIR) to the build even when ergo_audio uses another backend (Studio sonus plugin)" OFF)
set(_ergo_with_sonus OFF)
if(ERGO_AUDIO_BACKEND STREQUAL "sonus" OR ERGO_WITH_SONUS)
    set(_ergo_with_sonus ON)
endif()
# The Studio's sonus plugin is built whenever Sonus is in the build with the Studio.
set(_ergo_studio_sonus OFF)
if(_ergo_with_sonus AND ERGO_BUILD_STUDIO)
    set(_ergo_studio_sonus ON)
endif()
if(_ergo_with_sonus)
    include(cmake/ErgoSonus.cmake)
    ergo_sonus_add(TOOL_CORE ${_ergo_studio_sonus})
endif()

# As a subproject Ergo keeps its targets out of the host's `all`: only what the
# host links is built. Never while ERGO_BUILD_TESTS is ON, so registered tests
# are also built. The test gate is evaluated on every configure (not frozen
# into the option's cached default), so toggling ERGO_BUILD_TESTS in an
# existing build directory takes effect. Libraries are PIC so they also link
# into host shared modules / plugins.
if(_ergo_top)
    set(_ergo_exclude_default OFF)
else()
    set(_ergo_exclude_default ON)
endif()
option(ERGO_EXCLUDE_FROM_ALL
    "Keep Ergo's targets out of the default build (ignored while ERGO_BUILD_TESTS is ON; default: ON as a subproject)"
    ${_ergo_exclude_default})
if(ERGO_EXCLUDE_FROM_ALL AND ERGO_BUILD_TESTS)
    message(STATUS "ergo: ERGO_BUILD_TESTS=ON, so ERGO_EXCLUDE_FROM_ALL is ignored (tests are built by `all`)")
elseif(ERGO_EXCLUDE_FROM_ALL)
    set_property(DIRECTORY PROPERTY EXCLUDE_FROM_ALL ON)
endif()
option(ERGO_POSITION_INDEPENDENT_CODE "Build Ergo's libraries as position-independent code" ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ${ERGO_POSITION_INDEPENDENT_CODE})

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

# Lorica hardening options and ergo_hardening_mark_network(); applied to every
# target by ergo_harden_targets() at the end of this file (spec/setup/hardening.md).
include(ErgoHardening)

find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# ergo_common — small utility lib shared across modules. JSON codec; WS
# client in ergo_common_ws (kept apart so ergo_common stays socket-free).
# ---------------------------------------------------------------------------
add_library(ergo_common STATIC src/common/json_min.cpp src/common/env_var.cpp)
target_include_directories(ergo_common PUBLIC include)
add_library(ergo_common_ws STATIC src/common/ws_client.cpp)
target_include_directories(ergo_common_ws PUBLIC include)
target_link_libraries(ergo_common_ws PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(ergo_common_ws PUBLIC ws2_32)
endif()
ergo_hardening_mark_network(ergo_common_ws)

# ---------------------------------------------------------------------------
# Shared mini-gtest (header-only), bound into one static lib used by all tests
# ---------------------------------------------------------------------------
if(ERGO_BUILD_TESTS)
    enable_testing()
    add_library(ergo_gtest_main STATIC tests/gtest_main.cpp)
    target_include_directories(ergo_gtest_main PUBLIC third_party)

    add_executable(test_json_min tests/common/test_json_min.cpp)
    target_link_libraries(test_json_min PRIVATE ergo_common ergo_gtest_main)
    add_test(NAME test_json_min COMMAND test_json_min)
    add_executable(test_env_var tests/common/test_env_var.cpp)
    target_link_libraries(test_env_var PRIVATE ergo_common ergo_gtest_main)
    add_test(NAME test_env_var COMMAND test_env_var)
    add_executable(test_ws_client tests/common/test_ws_client.cpp)
    target_link_libraries(test_ws_client PRIVATE ergo_common_ws ergo_gtest_main)
    add_test(NAME test_ws_client COMMAND test_ws_client)
endif()

# ---------------------------------------------------------------------------
# Managed third-party libraries (fetched + compiled from pinned upstreams:
# curl / ...). The registry declares every managed dependency and
# opt-in builds the ones whose ERGO_WITH_<NAME> switch is ON. Engine lives in
# cmake/ErgoDependencies.cmake; per-lib wiring in cmake/deps/<name>.cmake.
# Header-only vendored libs (earcut/nanosvg/gtest) stay under third_party/ and
# are not managed here. See spec/setup/third-party-deps.md.
# ---------------------------------------------------------------------------
include("${CMAKE_CURRENT_LIST_DIR}/third_party/dependencies.cmake")

# LUDIARS package hub (Pictor / Tela ...). Must run before the module sections
# (they branch on if(TARGET pictor)). ERGO_PACKAGES unset = compatibility mode
# M0: nothing is acquired, existing targets are only recorded into
# <build>/ergo-packages.resolved.json. See spec/setup/packages.md.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/packages/ErgoPackages.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/ErgoModuleRequirements.cmake")
# Lorica: after the package hub, which may bring it in with a package.
ergo_hardening_setup()

# ---------------------------------------------------------------------------
# ergo_http — libcurl-backed synchronous HTTP client. The public header hides
# curl entirely (consumers link ergo_http, never <curl/curl.h>); curl is a
# PRIVATE link. Opt-in via -DERGO_BUILD_HTTP=ON (forces ERGO_WITH_CURL above).
# ---------------------------------------------------------------------------
if(ERGO_BUILD_HTTP)
    if(NOT TARGET CURL::libcurl)
        message(FATAL_ERROR
            "ERGO_BUILD_HTTP=ON but CURL::libcurl is unavailable. Ensure ERGO_WITH_CURL=ON "
            "and ERGO_FETCH_DEPENDENCIES=ON (or provide ERGO_SOURCE_DIR_CURL). No silent fallback.")
    endif()
    add_library(ergo_http
        src/http/curl_client.cpp
        src/http/curl_global.cpp)
    target_include_directories(ergo_http PUBLIC include)
    target_link_libraries(ergo_http PRIVATE CURL::libcurl)
    ergo_hardening_mark_network(ergo_http)

    if(ERGO_BUILD_TESTS)
        add_executable(test_http_client tests/http/test_http_client.cpp)
        target_link_libraries(test_http_client PRIVATE ergo_http ergo_gtest_main)
        add_test(NAME test_http_client COMMAND test_http_client)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_input — unified input (mouse/keyboard/gamepad/USB HID)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_INPUT)
    add_library(ergo_input
        src/input/input_buffer.cpp
        src/input/observer.cpp
        src/input/polling_thread.cpp
        src/input/mouse_device.cpp
        src/input/keyboard_device.cpp
        src/input/gamepad_device.cpp
        src/input/usb_device.cpp
        src/input/block_registry.cpp
        src/input/block_token.cpp
        src/input/block_gate.cpp
        src/input/held_suppression.cpp
        src/input/input_system.cpp
    )
    target_include_directories(ergo_input PUBLIC include)
    target_link_libraries(ergo_input PUBLIC Threads::Threads)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_input_dummy
            src/input/mouse_device_dummy.cpp
            src/input/keyboard_device_dummy.cpp
            src/input/gamepad_device_dummy.cpp
            src/input/usb_device_dummy.cpp
            src/input/input_system_dummy.cpp
            src/input/input_buffer_dummy.cpp
            src/input/double_buffer_dummy.cpp
            src/input/observer_dummy.cpp
            src/input/polling_thread_dummy.cpp
        )
        target_include_directories(ergo_input_dummy PUBLIC include)
        target_link_libraries(ergo_input_dummy PUBLIC Threads::Threads)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME
                test_double_buffer test_input_buffer test_observer test_polling_thread
                test_mouse_device test_keyboard_device test_gamepad_device test_usb_device
                test_input_system test_input_block)
            add_executable(${NAME} tests/input/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_input ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
        if(ERGO_BUILD_DUMMY)
            # EG-IN-5: the disabled build's block calls (the dummy factories need ergo_input).
            add_executable(test_input_block_dummy tests/input/test_input_block_dummy.cpp)
            target_link_libraries(test_input_block_dummy PRIVATE ergo_input_dummy ergo_input ergo_gtest_main)
            add_test(NAME test_input_block_dummy COMMAND test_input_block_dummy)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_particle — CPU sim + (optional) Pictor Vulkan billboard renderer
# ---------------------------------------------------------------------------
if(ERGO_BUILD_PARTICLE)
    set(_PART_SRC
        src/particle/effect_config.cpp
        src/particle/particle_system.cpp
    )
    add_library(ergo_particle ${_PART_SRC})
    target_include_directories(ergo_particle PUBLIC include)
    target_link_libraries(ergo_particle PUBLIC Threads::Threads)

    if(TARGET pictor AND ERGO_PARTICLE_HAS_RENDERER)
        find_package(Vulkan QUIET)
        if(Vulkan_FOUND)
            target_sources(ergo_particle PRIVATE src/particle/renderer.cpp)
            target_link_libraries(ergo_particle PUBLIC pictor Vulkan::Vulkan)
            target_compile_definitions(ergo_particle PUBLIC ERGO_PARTICLE_HAS_RENDERER=1)
            if(Vulkan_GLSLC_EXECUTABLE)
                set(_PART_SHADERS
                    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/particle.vert
                    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/particle.frag
                )
                set(_PART_SPIRV)
                foreach(SHADER ${_PART_SHADERS})
                    get_filename_component(N ${SHADER} NAME)
                    set(OUT ${CMAKE_BINARY_DIR}/shaders/${N}.spv)
                    add_custom_command(
                        OUTPUT ${OUT}
                        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/shaders
                        COMMAND ${Vulkan_GLSLC_EXECUTABLE} ${SHADER} -o ${OUT}
                        DEPENDS ${SHADER}
                        COMMENT "Compiling ${N} -> SPIR-V")
                    list(APPEND _PART_SPIRV ${OUT})
                endforeach()
                add_custom_target(ergo_particle_shaders ALL DEPENDS ${_PART_SPIRV})
                add_dependencies(ergo_particle ergo_particle_shaders)
            endif()
            message(STATUS "ergo_particle: renderer enabled (Pictor + Vulkan)")
        else()
            message(STATUS "ergo_particle: renderer requested but Vulkan not found")
        endif()
    endif()

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_particle_dummy src/particle/particle_dummy.cpp)
        target_include_directories(ergo_particle_dummy PUBLIC include)
        target_link_libraries(ergo_particle_dummy PUBLIC Threads::Threads)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_effect_config test_particle_system)
            add_executable(${NAME} tests/particle/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_particle ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()

    # ergo_particle_link — receive-only feeder for Ergo Studio's `particle`
    # plugin over ergo_common_ws. Separate so ergo_particle stays socket-free.
    option(ERGO_BUILD_PARTICLE_LINK "Build ergo_particle_link (WS feeder for the particle plugin)" ON)
    if(ERGO_BUILD_PARTICLE_LINK)
        add_library(ergo_particle_link src/particle/editor_link.cpp)
        target_include_directories(ergo_particle_link PUBLIC include)
        target_link_libraries(ergo_particle_link PUBLIC ergo_particle PRIVATE ergo_common_ws ergo_common)
        if(ERGO_BUILD_TESTS)
            add_executable(test_editor_link tests/particle/test_editor_link.cpp)
            target_link_libraries(test_editor_link PRIVATE ergo_particle_link ergo_gtest_main)
            add_test(NAME test_editor_link COMMAND test_editor_link)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_bind — outbound WS client publishing host vars to the unified
# Ergo Studio's `variable` plugin (tools/studio/plugins/variable)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_BIND)
    add_library(ergo_bind
        src/bind/types.cpp
        src/bind/bind_engine.cpp
    )
    target_include_directories(ergo_bind PUBLIC include)
    target_compile_definitions(ergo_bind PUBLIC ERGO_BIND_ENABLED=1)
    target_link_libraries(ergo_bind PUBLIC ergo_common ergo_common_ws Threads::Threads)
    # VarKind is a closed wire-protocol enum (no runtime converter registry by
    # design). Guard against it drifting: any switch over an enum that omits a
    # case with no default label is a hard error, so adding a new VarKind fails
    # to compile until every codec switch (value_to_json / json_to_value /
    # Value::equals / to_string) handles it.
    if(MSVC)
        target_compile_options(ergo_bind PRIVATE /we4062)
    else()
        target_compile_options(ergo_bind PRIVATE -Werror=switch)
    endif()

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_bind_dummy src/bind/bind_dummy.cpp)
        target_include_directories(ergo_bind_dummy PUBLIC include)
        target_link_libraries(ergo_bind_dummy PUBLIC Threads::Threads)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_types test_bind_engine)
            add_executable(${NAME} tests/bind/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_bind ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_actor — scene-graph binding base class (depends on ergo_bind)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_ACTOR AND ERGO_BUILD_BIND)
    add_library(ergo_actor src/actor/actor.cpp)
    target_include_directories(ergo_actor PUBLIC include)
    target_link_libraries(ergo_actor PUBLIC ergo_bind)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_actor_dummy src/actor/actor_dummy.cpp)
        target_include_directories(ergo_actor_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_actor tests/actor/test_actor.cpp)
        target_link_libraries(test_actor PRIVATE ergo_actor ergo_gtest_main)
        add_test(NAME test_actor COMMAND test_actor)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_cast - bundles Actors into a named Scene for batch lifecycle mgmt.
#   Non-owning (holds raw Actor*, never deletes) and render-independent
#   (includes neither Pictor nor ergo_render). Provides bulk + per-actor
#   activate/deactivate and snapshot/restore only. Sits on top of ergo_actor
#   (Actor is a foundational base type, so this is not a layering violation;
#   ergo_scene likewise builds on Actor).
# ---------------------------------------------------------------------------
if(ERGO_BUILD_CAST AND ERGO_BUILD_ACTOR AND ERGO_BUILD_BIND)
    add_library(ergo_cast src/cast/scene.cpp)
    target_include_directories(ergo_cast PUBLIC include)
    target_link_libraries(ergo_cast PUBLIC ergo_actor)

    if(ERGO_BUILD_TESTS)
        add_executable(test_scene_cast tests/cast/test_scene.cpp)
        target_link_libraries(test_scene_cast PRIVATE ergo_cast ergo_gtest_main)
        add_test(NAME test_scene_cast COMMAND test_scene_cast)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_scene - serializable look-dev scene document (+ field-level patches).
# ---------------------------------------------------------------------------
if(ERGO_BUILD_SCENE)
    add_library(ergo_scene src/scene/scene.cpp src/scene/scene_patch.cpp)
    target_include_directories(ergo_scene PUBLIC include)
    target_link_libraries(ergo_scene PUBLIC ergo_common)

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_scene test_scene_patch)
            add_executable(${NAME} tests/scene/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_scene ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()

    # ergo_scene_link — engine client for Ergo Studio's `scene_editor` plugin
    # (publish scenes, apply patches) over ergo_common_ws.
    option(ERGO_BUILD_SCENE_LINK "Build ergo_scene_link (WS client for the scene_editor plugin)" ON)
    if(ERGO_BUILD_SCENE_LINK)
        add_library(ergo_scene_link src/scene/editor_link.cpp)
        target_include_directories(ergo_scene_link PUBLIC include)
        target_link_libraries(ergo_scene_link PUBLIC ergo_scene PRIVATE ergo_common_ws)
        if(ERGO_BUILD_TESTS)
            add_executable(test_scene_editor_link tests/scene/test_scene_editor_link.cpp)
            target_link_libraries(test_scene_editor_link PRIVATE ergo_scene_link ergo_gtest_main)
            add_test(NAME test_scene_editor_link COMMAND test_scene_editor_link)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_sound — WAV decode, streaming, mixing engine, waveform, quantizer
# ---------------------------------------------------------------------------
if(ERGO_BUILD_SOUND)
    add_library(ergo_sound
        src/sound/audio_decoder.cpp
        src/sound/audio_stream.cpp
        src/sound/audio_engine.cpp
        src/sound/waveform_processor.cpp
        src/sound/quantizer.cpp
    )
    target_include_directories(ergo_sound PUBLIC include)
    target_link_libraries(ergo_sound PUBLIC Threads::Threads)
    # MSVC: enable M_PI et al from <cmath>. Propagated to dependents
    # (notably the sound tests that sample sine waves).
    target_compile_definitions(ergo_sound PUBLIC _USE_MATH_DEFINES)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_sound_dummy src/sound/sound_dummy.cpp)
        target_include_directories(ergo_sound_dummy PUBLIC include)
        target_link_libraries(ergo_sound_dummy PUBLIC Threads::Threads)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME
                test_audio_decoder test_audio_stream test_audio_engine
                test_waveform_processor test_quantizer)
            add_executable(${NAME} tests/sound/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_sound ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_gpu_particle — Shuriken-style GPU compute particle module.
# Pure C++ module; GPU backend is an abstract interface (`IGpuBackend`)
# supplied by host integration layers (Vulkan / WebGPU). Compute shaders
# are baked to SPIR-V when glslc is available.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_GPU_PARTICLE)
    add_library(ergo_gpu_particle
        src/gpu_particle/curve.cpp
        src/gpu_particle/emitter_descriptor.cpp
        src/gpu_particle/particle_system.cpp
    )
    target_include_directories(ergo_gpu_particle PUBLIC include)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_gpu_particle_dummy
            src/gpu_particle/curve_dummy.cpp
            src/gpu_particle/emitter_descriptor_dummy.cpp
            src/gpu_particle/particle_system_dummy.cpp
        )
        target_include_directories(ergo_gpu_particle_dummy PUBLIC include)
    endif()

    if(ERGO_GPU_PARTICLE_COMPILE_SHADERS)
        find_package(Vulkan QUIET COMPONENTS glslc)
        if(Vulkan_GLSLC_EXECUTABLE)
            set(_GPU_PART_SHADERS
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/particle_spawn.comp
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/particle_update.comp
            )
            set(_GPU_PART_SPV)
            foreach(SRC ${_GPU_PART_SHADERS})
                get_filename_component(N ${SRC} NAME)
                set(OUT ${CMAKE_BINARY_DIR}/shaders/${N}.spv)
                add_custom_command(
                    OUTPUT  ${OUT}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/shaders
                    COMMAND ${Vulkan_GLSLC_EXECUTABLE} ${SRC} -o ${OUT}
                    DEPENDS ${SRC}
                    COMMENT "ergo_gpu_particle: compiling ${N} -> SPIR-V")
                list(APPEND _GPU_PART_SPV ${OUT})
            endforeach()
            add_custom_target(ergo_gpu_particle_shaders ALL DEPENDS ${_GPU_PART_SPV})
            add_dependencies(ergo_gpu_particle ergo_gpu_particle_shaders)
        else()
            message(STATUS "ergo_gpu_particle: glslc not found — SPIR-V bake skipped")
        endif()
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_curve test_emitter_descriptor test_particle_system)
            # test_particle_system name collision with ergo_particle — disambiguate.
            if("${NAME}" STREQUAL "test_particle_system")
                set(TGT gpu_test_particle_system)
            else()
                set(TGT ${NAME})
            endif()
            add_executable(${TGT} tests/gpu_particle/${NAME}.cpp)
            target_link_libraries(${TGT} PRIVATE ergo_gpu_particle ergo_gtest_main)
            add_test(NAME ${TGT} COMMAND ${TGT})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_frame — per-frame tick counter + rolling FPS
# ---------------------------------------------------------------------------
if(ERGO_BUILD_FRAME)
    add_library(ergo_frame src/frame/counter.cpp)
    target_include_directories(ergo_frame PUBLIC include)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_frame_dummy src/frame/frame_dummy.cpp)
        target_include_directories(ergo_frame_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_counter tests/frame/test_counter.cpp)
        target_link_libraries(test_counter PRIVATE ergo_frame ergo_gtest_main)
        add_test(NAME test_counter COMMAND test_counter)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_profile — performance timeline via AOP-style marker injection
# ---------------------------------------------------------------------------
if(ERGO_BUILD_PROFILE)
    add_library(ergo_profile STATIC src/profile/profile.cpp)
    target_include_directories(ergo_profile PUBLIC include)
    target_compile_definitions(ergo_profile PUBLIC ERGO_PROFILE_ENABLED=1)
    target_link_libraries(ergo_profile PUBLIC Threads::Threads)
    if(WIN32)
        # GetProcessMemoryInfo (RSS sampling) lives in Psapi.
        target_link_libraries(ergo_profile PRIVATE psapi)
    endif()

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_profile_dummy src/profile/profile_dummy.cpp)
        target_include_directories(ergo_profile_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_profile tests/profile/test_profile.cpp)
        target_link_libraries(test_profile PRIVATE ergo_profile ergo_gtest_main)
        target_link_libraries(test_profile PRIVATE Threads::Threads)
        add_test(NAME test_profile COMMAND test_profile)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_perf — frame statistics, frame-budget quality governor, spec estimate
# ---------------------------------------------------------------------------
if(ERGO_BUILD_PERF)
    add_library(ergo_perf STATIC
        src/perf/rolling_series.cpp
        src/perf/frame_stats.cpp
        src/perf/perf_report.cpp
        src/perf/quality_ladder.cpp
        src/perf/quality_governor.cpp
        src/perf/spec_estimate.cpp)
    target_include_directories(ergo_perf PUBLIC include)

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_frame_stats test_quality_governor test_spec_estimate)
            add_executable(${NAME} tests/perf/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_perf ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_log — 4-level logger with frame-number prefix (injectable source)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_LOG)
    add_library(ergo_log src/log/log.cpp)
    target_include_directories(ergo_log PUBLIC include)
    target_link_libraries(ergo_log PUBLIC Threads::Threads)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_log_dummy src/log/log_dummy.cpp)
        target_include_directories(ergo_log_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_log tests/log/test_log.cpp)
        target_link_libraries(test_log PRIVATE ergo_log ergo_gtest_main)
        target_link_libraries(test_log PRIVATE Threads::Threads)
        add_test(NAME test_log COMMAND test_log)
        add_executable(test_log_sink tests/log/test_log_sink.cpp)
        target_link_libraries(test_log_sink PRIVATE ergo_log ergo_gtest_main Threads::Threads)
        add_test(NAME test_log_sink COMMAND test_log_sink)
    endif()

    # ergo_log_live — LiveSink streaming records to Ergo Studio's `log` plugin
    # over ergo_common_ws. Separate so ergo_log stays socket-free.
    option(ERGO_BUILD_LOG_LIVE "Build ergo_log_live (LiveSink for the log plugin)" ON)
    if(ERGO_BUILD_LOG_LIVE AND TARGET ergo_common_ws)
        add_library(ergo_log_live src/log/live_sink.cpp)
        target_include_directories(ergo_log_live PUBLIC include)
        target_link_libraries(ergo_log_live PUBLIC ergo_log PRIVATE ergo_common_ws ergo_common)
        if(ERGO_BUILD_TESTS)
            add_executable(test_live_sink tests/log/test_live_sink.cpp)
            target_link_libraries(test_live_sink PRIVATE ergo_log_live ergo_common ergo_gtest_main)
            add_test(NAME test_live_sink COMMAND test_live_sink)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_io — minimal file / path I/O wrapper (thin over <filesystem>)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_IO)
    add_library(ergo_io src/io/file.cpp)
    target_include_directories(ergo_io PUBLIC include)
    # GCC < 9 splits <filesystem> into its own library; MSVC / Clang / newer
    # GCC fold it into libstdc++. Link unconditionally on GCC to stay safe.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_link_libraries(ergo_io PUBLIC stdc++fs)
    endif()

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_io_dummy src/io/file_dummy.cpp)
        target_include_directories(ergo_io_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_file tests/io/test_file.cpp)
        target_link_libraries(test_file PRIVATE ergo_io ergo_gtest_main)
        add_test(NAME test_file COMMAND test_file)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_audio — game audio wrapper. FMOD Core by default (auto-detected);
# dummy backend when the SDK is missing so hosts link unconditionally.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_AUDIO)
    set(_ERGO_AUDIO_USE_FMOD OFF)
    if(ERGO_AUDIO_BACKEND STREQUAL "auto" OR ERGO_AUDIO_BACKEND STREQUAL "fmod")
        if(ERGO_AUDIO_BACKEND STREQUAL "fmod")
            find_package(FMOD REQUIRED)
        else()
            find_package(FMOD QUIET)
        endif()
        if(FMOD_FOUND)
            set(_ERGO_AUDIO_USE_FMOD ON)
        endif()
    endif()

    if(ERGO_AUDIO_BACKEND STREQUAL "sonus")
        # Sonus' C API only (Sonus::sonus): ergo_audio stays C++17 and its public
        # header names no Sonus type (spec/module/audio_sonus.md).
        add_library(ergo_audio
            src/audio/audio_engine_sonus.cpp
            src/audio/sonus/log_text.cpp
            src/audio/sonus/result_text.cpp
            src/audio/sonus/sonus_options.cpp
            src/audio/sonus/sound_buffers.cpp
            src/audio/sonus/web_audio.cpp
            src/audio/wav_pcm.cpp
        )
        target_link_libraries(ergo_audio PUBLIC Threads::Threads PRIVATE Sonus::sonus)
        target_compile_definitions(ergo_audio PUBLIC ERGO_AUDIO_BACKEND_SONUS=1)
        if(ERGO_SONUS_WEB_AUDIO_INCLUDE)
            # Only snd/platform/web_audio.hpp is read from it (C++17 clean, no Sonus types escape).
            target_include_directories(ergo_audio PRIVATE "${ERGO_SONUS_WEB_AUDIO_INCLUDE}")
            target_compile_definitions(ergo_audio PRIVATE ERGO_AUDIO_SONUS_WEB_AUDIO=1)
        endif()
        if(EMSCRIPTEN)
            # Browser: Sonus' threads are pthreads made inside snd_create() on the page's main
            # thread, which cannot wait for a new worker to start; a pool started before main()
            # avoids that. Sonus' default threads: audio + 2 realtime + 2 normal workers + IO.
            # The worklet flags (-sAUDIO_WORKLET / -sWASM_WORKERS) come from Sonus' platform target.
            set(ERGO_AUDIO_WEB_PTHREAD_POOL_SIZE 8 CACHE STRING
                "Emscripten: -sPTHREAD_POOL_SIZE that ergo_audio (Sonus) gives the executable; 0 = the host sets it")
            target_link_options(ergo_audio INTERFACE "-pthread")
            if(ERGO_AUDIO_WEB_PTHREAD_POOL_SIZE GREATER 0)
                target_link_options(ergo_audio INTERFACE "SHELL:-sPTHREAD_POOL_SIZE=${ERGO_AUDIO_WEB_PTHREAD_POOL_SIZE}")
            endif()
        endif()
        if(ERGO_SONUS_LIVELINK AND NOT EMSCRIPTEN)
            target_compile_definitions(ergo_audio PRIVATE ERGO_AUDIO_SONUS_LIVELINK=1)
        endif()
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(ergo_audio PRIVATE -Wall -Wextra)
        endif()
        # Sonus is static and its OS libraries (ALSA / WASAPI / Core Audio) are system
        # ones: nothing to stage next to the executable.
        set_property(TARGET ergo_audio PROPERTY ERGO_AUDIO_BACKEND sonus)
        message(STATUS "ergo_audio: backend = Sonus (${ERGO_SONUS_DIR})")
    elseif(ERGO_AUDIO_BACKEND STREQUAL "miniaudio")
        # Only when asked for: the fetch is then mandatory (no silent downgrade to dummy).
        include(deps/miniaudio)
        add_library(ergo_audio src/audio/audio_engine_miniaudio.cpp)
        target_link_libraries(ergo_audio PUBLIC Threads::Threads PRIVATE miniaudio)
        target_compile_definitions(ergo_audio PUBLIC ERGO_AUDIO_BACKEND_MINIAUDIO=1)
        # miniaudio is compiled into ergo_audio and loads the OS audio libraries at run time.
        set_property(TARGET ergo_audio PROPERTY ERGO_AUDIO_BACKEND miniaudio)
        message(STATUS "ergo_audio: backend = miniaudio")
    elseif(_ERGO_AUDIO_USE_FMOD)
        add_library(ergo_audio src/audio/audio_engine_fmod.cpp)
        target_link_libraries(ergo_audio PUBLIC FMOD::FMOD Threads::Threads)
        target_compile_definitions(ergo_audio PUBLIC ERGO_AUDIO_BACKEND_FMOD=1)
        # ergo_audio_stage_runtime() reads these from the host's scope, which
        # cannot see FindFMOD's directory variables.
        set_property(TARGET ergo_audio PROPERTY ERGO_AUDIO_BACKEND fmod)
        if(FMOD_RUNTIME AND EXISTS "${FMOD_RUNTIME}")
            set_property(TARGET ergo_audio PROPERTY ERGO_RUNTIME_FILES "${FMOD_RUNTIME}")
        else()
            message(WARNING "ergo_audio: FMOD backend but the runtime (fmod.dll / libfmod.so / "
                "libfmod.dylib) was not found next to ${FMOD_LIBRARY}; "
                "ergo_audio_stage_runtime() cannot stage it")
        endif()
        message(STATUS "ergo_audio: backend = FMOD (${FMOD_LIBRARY})")
    else()
        add_library(ergo_audio src/audio/audio_engine_dummy.cpp)
        target_compile_definitions(ergo_audio PUBLIC ERGO_AUDIO_BACKEND_DUMMY=1)
        set_property(TARGET ergo_audio PROPERTY ERGO_AUDIO_BACKEND dummy)
        if(ERGO_AUDIO_BACKEND STREQUAL "fmod")
            message(FATAL_ERROR "ergo_audio: ERGO_AUDIO_BACKEND=fmod but FMOD SDK not found. Set FMOD_SDK_DIR.")
        endif()
        message(STATUS "ergo_audio: backend = Dummy (set FMOD_SDK_DIR + reconfigure for FMOD)")
    endif()
    target_include_directories(ergo_audio PUBLIC include)

    if(ERGO_BUILD_TESTS)
        # Name-disambiguated from ergo_sound's existing test_audio_engine.
        add_executable(test_ergo_audio tests/audio/test_ergo_audio.cpp)
        target_link_libraries(test_ergo_audio PRIVATE ergo_audio ergo_gtest_main)
        add_test(NAME test_ergo_audio COMMAND test_ergo_audio)
        if(ERGO_AUDIO_BACKEND STREQUAL "sonus")
            # The Sonus backend itself: WAV decoding, volume / pitch, buffer release, the live
            # link. Hermetic (generated WAV, Sonus' manual output device: no sound card).
            add_executable(test_ergo_audio_sonus tests/audio/test_ergo_audio_sonus.cpp)
            target_include_directories(test_ergo_audio_sonus PRIVATE src/audio)
            target_link_libraries(test_ergo_audio_sonus PRIVATE ergo_audio ergo_gtest_main)
            # Fixtures made by other tools (tests/audio/fixtures/figmentum: a Figmentum sound).
            target_compile_definitions(test_ergo_audio_sonus PRIVATE
                ERGO_AUDIO_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/audio/fixtures")
            if(ERGO_SONUS_LIVELINK)
                target_compile_definitions(test_ergo_audio_sonus PRIVATE ERGO_AUDIO_SONUS_TEST_LIVELINK=1)
            endif()
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(test_ergo_audio_sonus PRIVATE -Wall -Wextra)
            endif()
            add_test(NAME test_ergo_audio_sonus COMMAND test_ergo_audio_sonus)
            set_tests_properties(test_ergo_audio_sonus PROPERTIES TIMEOUT 300)
        endif()
        # ergo_audio_stage_runtime() called from a host's scope against a fake
        # FMOD SDK (configures + builds a small host project).
        add_test(NAME test_audio_stage_runtime
            COMMAND ${CMAKE_COMMAND}
                -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/audio/stage_runtime
                -DERGO_TEST_GENERATOR=${CMAKE_GENERATOR}
                -DERGO_TEST_PLATFORM=${CMAKE_GENERATOR_PLATFORM}
                -DERGO_TEST_TOOLSET=${CMAKE_GENERATOR_TOOLSET}
                -DERGO_TEST_INSTANCE=${CMAKE_GENERATOR_INSTANCE}
                -DERGO_TEST_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
                -DERGO_TEST_CXX_COMPILER=${CMAKE_CXX_COMPILER}
                -DERGO_TEST_CXX_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/audio/test_audio_stage_runtime.cmake)
        set_tests_properties(test_audio_stage_runtime PROPERTIES LABELS host TIMEOUT 600)
    endif()
endif()

# Host helper: stage the FMOD runtime (fmod.dll / libfmod.so / libfmod.dylib)
# next to an executable so it loads at launch without PATH tweaks. Defined
# even with ERGO_BUILD_AUDIO=OFF (then it says so), and it reads only
# ergo_audio's target properties: a function sees its caller's variables, and
# the caller is the host, not Ergo's directory.
#   Dummy backend          -> nothing to stage, returns quietly
#   Sonus backend          -> nothing to stage (static; ALSA / WASAPI / Core Audio are system libraries)
#   FMOD + runtime found   -> POST_BUILD copy next to TARGET
#   FMOD + runtime missing -> WARNING (never silent on the FMOD backend)
#
# Usage (from host CMakeLists):
#     add_executable(mygame ...)
#     target_link_libraries(mygame PRIVATE ergo_audio)
#     ergo_audio_stage_runtime(mygame)
function(ergo_audio_stage_runtime TARGET)
    if(NOT TARGET ${TARGET})
        message(FATAL_ERROR "ergo_audio_stage_runtime: target '${TARGET}' does not exist. "
            "Call it after add_executable(${TARGET} ...).")
    endif()
    if(NOT TARGET ergo_audio)
        message(FATAL_ERROR "ergo_audio_stage_runtime(${TARGET}): ergo_audio does not exist "
            "(ERGO_BUILD_AUDIO=OFF). Set ERGO_BUILD_AUDIO=ON or drop the call.")
    endif()
    get_target_property(_backend ergo_audio ERGO_AUDIO_BACKEND)
    if(_backend STREQUAL "dummy" OR _backend STREQUAL "sonus")
        # Sonus: static libraries + system audio libraries, nothing to stage.
        return()
    endif()
    get_target_property(_runtime ergo_audio ERGO_RUNTIME_FILES)
    if(_runtime)
        add_custom_command(TARGET ${TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_runtime} "$<TARGET_FILE_DIR:${TARGET}>/"
            COMMENT "Staging FMOD runtime next to ${TARGET}: ${_runtime}"
            VERBATIM)
    else()
        message(WARNING "ergo_audio_stage_runtime(${TARGET}): ergo_audio uses FMOD but no "
            "runtime file was resolved, so nothing is staged. Check FMOD_SDK_DIR.")
    endif()
endfunction()

# ---------------------------------------------------------------------------
# ergo_world_time — global time-scale composer for hit-stop / hit-slow
# ---------------------------------------------------------------------------
if(ERGO_BUILD_WORLD_TIME)
    add_library(ergo_world_time
        src/world_time/world_time.cpp
        src/world_time/pause_requests.cpp)
    target_include_directories(ergo_world_time PUBLIC include)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_world_time_dummy src/world_time/world_time_dummy.cpp)
        target_include_directories(ergo_world_time_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_world_time tests/world_time/test_world_time.cpp)
        target_link_libraries(test_world_time PRIVATE ergo_world_time ergo_gtest_main)
        add_test(NAME test_world_time COMMAND test_world_time)
        if(ERGO_BUILD_DUMMY)
            add_executable(test_world_time_dummy tests/world_time/test_world_time_dummy.cpp)
            target_link_libraries(test_world_time_dummy PRIVATE ergo_world_time_dummy ergo_gtest_main)
            add_test(NAME test_world_time_dummy COMMAND test_world_time_dummy)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_blackboard — global named-property registry with category lifecycle
# ---------------------------------------------------------------------------
if(ERGO_BUILD_BLACKBOARD)
    add_library(ergo_blackboard src/blackboard/blackboard.cpp)
    target_include_directories(ergo_blackboard PUBLIC include)

    if(ERGO_BUILD_DUMMY)
        add_library(ergo_blackboard_dummy src/blackboard/blackboard_dummy.cpp)
        target_include_directories(ergo_blackboard_dummy PUBLIC include)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_blackboard tests/blackboard/test_blackboard.cpp)
        target_link_libraries(test_blackboard PRIVATE ergo_blackboard ergo_gtest_main)
        add_test(NAME test_blackboard COMMAND test_blackboard)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_ui — headless SVG raster + 9-slice frame composer for UI
# ---------------------------------------------------------------------------
if(ERGO_BUILD_UI)
    add_library(ergo_ui STATIC
        src/ui/svg_raster.cpp
        src/ui/nine_slice.cpp
        src/ui/gradient.cpp
        src/ui/line_glow.cpp
    )
    target_include_directories(ergo_ui PUBLIC include)
    # nanoSVG is header-only and used only by svg_raster.cpp. PRIVATE so
    # downstream targets don't accidentally rely on the vendored path.
    target_include_directories(ergo_ui PRIVATE third_party)

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_nine_slice test_svg_raster test_gradient test_line_glow)
            add_executable(${NAME} tests/ui/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_ui ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_custos — Custos remote-test runner と話す in-process HTTP ブリッジ
# ---------------------------------------------------------------------------
if(ERGO_BUILD_CUSTOS)
    add_library(ergo_custos STATIC
        src/custos/custos_module.cpp
        src/custos/http_server.cpp
        src/custos/png_writer.cpp
        src/custos/request_head.cpp
    )
    target_include_directories(ergo_custos PUBLIC include)
    target_include_directories(ergo_custos PRIVATE third_party)
    target_link_libraries(ergo_custos PUBLIC Threads::Threads)
    ergo_hardening_mark_network(ergo_custos)
    if(WIN32)
        target_link_libraries(ergo_custos PRIVATE ws2_32)
    endif()
    # MSVC は BOM なし UTF-8 を CodePage 932 (Shift-JIS) として読むので、
    # 日本語コメントを含む source は /utf-8 を渡す必要がある。
    if(MSVC)
        target_compile_options(ergo_custos PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_http_server test_custos_module test_request_head)
            add_executable(${NAME} tests/custos/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_custos ergo_gtest_main)
            if(MSVC)
                target_compile_options(${NAME} PRIVATE /utf-8)
            endif()
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_math — C++20 generic math (vec / mat / batch / pool)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_MATH)
    add_library(ergo_math STATIC src/math/math.cpp)
    target_include_directories(ergo_math PUBLIC include)
    # ergo_math は C++20 concepts を使う。ターゲットだけ標準を上書きする。
    set_target_properties(ergo_math PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    # MSVC は BOM なし UTF-8 を CodePage 932 として読むので /utf-8 を渡す。
    if(MSVC)
        target_compile_options(ergo_math PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_math tests/math/test_math.cpp)
        target_link_libraries(test_math PRIVATE ergo_math ergo_gtest_main)
        set_target_properties(test_math PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
        if(MSVC)
            target_compile_options(test_math PRIVATE /utf-8)
        endif()
        add_test(NAME test_math COMMAND test_math)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_physics2d — 2D rigid body physics engine (Box2D-like)
#   Shape(Circle/Polygon), Body, World, ContactEvent
#   Sequential impulse solver + SAT narrowphase + N² AABB broadphase
#   Uses ergo_math ObjectPool/Vec2 for DoD body storage
# ---------------------------------------------------------------------------
if(ERGO_BUILD_PHYSICS2D)
    file(GLOB PHYSICS2D_SRC src/physics2d/*.cpp)
    add_library(ergo_physics2d STATIC ${PHYSICS2D_SRC})
    target_include_directories(ergo_physics2d PUBLIC include)
    target_link_libraries(ergo_physics2d PUBLIC ergo_math)
    set_target_properties(ergo_physics2d PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
    )
    if(MSVC)
        target_compile_options(ergo_physics2d PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_physics2d tests/physics2d/test_physics2d.cpp)
        target_link_libraries(test_physics2d PRIVATE ergo_physics2d ergo_gtest_main)
        set_target_properties(test_physics2d PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
        )
        if(MSVC)
            target_compile_options(test_physics2d PRIVATE /utf-8)
        endif()
        add_test(NAME test_physics2d COMMAND test_physics2d)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_health — minimal HP component (game-lexicon: health-system)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_HEALTH)
    add_library(ergo_health STATIC src/health/health.cpp)
    target_include_directories(ergo_health PUBLIC include)
    # MSVC は BOM なし UTF-8 を CodePage 932 として読むので /utf-8 を渡す。
    if(MSVC)
        target_compile_options(ergo_health PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_health tests/health/test_health.cpp)
        target_link_libraries(test_health PRIVATE ergo_health ergo_gtest_main)
        add_test(NAME test_health COMMAND test_health)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_resource — tag-driven resource selection & loading (Clio の C++ 移植)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_RESOURCE)
    # catalog.cpp / loader.cpp read manifests and resource bytes through
    # ergo_io (see their #include "ergo/io/file.h"); there is no IO-less
    # code path. Fail fast at configure time instead of a cryptic LNK1181
    # from linking a target that ERGO_BUILD_IO=OFF never created.
    if(NOT ERGO_BUILD_IO)
        message(FATAL_ERROR
            "ERGO_BUILD_RESOURCE=ON but ERGO_BUILD_IO=OFF. ergo_resource reads "
            "manifests/resources via ergo_io and has no non-IO fallback. Set "
            "ERGO_BUILD_IO=ON (or ERGO_BUILD_RESOURCE=OFF). No silent fallback.")
    endif()
    add_library(ergo_resource STATIC
        src/resource/catalog.cpp
        src/resource/loader.cpp
        src/resource/resolver.cpp
        src/resource/tag_scorer.cpp)
    target_include_directories(ergo_resource PUBLIC include)
    target_link_libraries(ergo_resource PUBLIC ergo_common ergo_io)
    if(MSVC)
        target_compile_options(ergo_resource PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME tag_scorer catalog resolver loader)
            add_executable(test_resource_${NAME} tests/resource/test_${NAME}.cpp)
            target_link_libraries(test_resource_${NAME} PRIVATE ergo_resource ergo_gtest_main)
            add_test(NAME test_resource_${NAME} COMMAND test_resource_${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_situation — situation definitions: three-valued conditions, layered
# selection, key blending, load / check / export (spec/feature/module/situation.md).
#   ergo_situation_stage — puts the world into a situation from a recipe
#     (scenes / cast / blackboard / camera / assets), reusing what it parsed and loaded.
#   ergo_situation_link  — game-side client of Ergo Studio's `situation` plugin.
#   ergo_situation_trace — keeps a trace while the game runs (screen / facts / sound at one time);
#     writes nothing without ERGO_SITUATION_DEV.
#   ergo_situation_observe — trace + observation cards -> segments, conditions, drafts. A development
#     tool: a game never links it. ergo_situation_cli runs it from files to files.
# ERGO_BUILD_SITUATION_LINK also decides ERGO_SITUATION_DEV: a shipping build turns
# it OFF and pin / preview / fact overrides / staging stop working.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_SITUATION)
    option(ERGO_BUILD_SITUATION_STAGE "Build ergo_situation_stage (stage a situation from a recipe; needs ergo_scene / ergo_cast / ergo_blackboard / ergo_resource)" ON)
    option(ERGO_BUILD_SITUATION_LINK "Build ergo_situation_link (WS client for the situation plugin) and define ERGO_SITUATION_DEV" ON)
    option(ERGO_BUILD_SITUATION_TRACE "Build ergo_situation_trace (trace writer / reader)" ON)
    option(ERGO_BUILD_SITUATION_OBSERVE "Build ergo_situation_observe (segments and drafts from a trace) and ergo_situation_cli" ON)

    add_library(ergo_situation
        src/situation/check.cpp
        src/situation/condition.cpp
        src/situation/condition_json.cpp
        src/situation/contained_files.cpp
        src/situation/definition.cpp
        src/situation/facts.cpp
        src/situation/json_util.cpp
        src/situation/load.cpp
        src/situation/lock.cpp
        src/situation/pack.cpp
        src/situation/runtime.cpp
        src/situation/set_parse.cpp
        src/situation/stage_recipe.cpp
        src/situation/value.cpp)
    target_include_directories(ergo_situation PUBLIC include)
    target_link_libraries(ergo_situation PUBLIC ergo_common)
    if(ERGO_BUILD_SITUATION_LINK)
        target_compile_definitions(ergo_situation PUBLIC ERGO_SITUATION_DEV=1)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME condition selection blend load_check)
            add_executable(test_situation_${NAME} tests/situation/test_${NAME}.cpp)
            target_link_libraries(test_situation_${NAME} PRIVATE ergo_situation ergo_gtest_main)
            add_test(NAME test_situation_${NAME} COMMAND test_situation_${NAME})
        endforeach()
    endif()

    set(_ergo_situation_stage_missing "")
    foreach(_tgt ergo_scene ergo_cast ergo_blackboard ergo_resource)
        if(NOT TARGET ${_tgt})
            list(APPEND _ergo_situation_stage_missing ${_tgt})
        endif()
    endforeach()
    if(ERGO_BUILD_SITUATION_STAGE AND _ergo_situation_stage_missing)
        list(JOIN _ergo_situation_stage_missing ", " _ergo_situation_stage_missing)
        message(STATUS "ergo_situation_stage: not built (no ${_ergo_situation_stage_missing})")
    elseif(ERGO_BUILD_SITUATION_STAGE)
        add_library(ergo_situation_stage
            src/situation/stage_blackboard.cpp
            src/situation/stage_cache.cpp
            src/situation/stage_cast.cpp
            src/situation/stage_director.cpp
            src/situation/stage_plan.cpp
            src/situation/stage_report.cpp
            src/situation/stage_scene_graph.cpp)
        target_include_directories(ergo_situation_stage PUBLIC include)
        target_link_libraries(ergo_situation_stage
            PUBLIC ergo_situation ergo_scene ergo_cast ergo_blackboard ergo_resource)
        if(ERGO_BUILD_TESTS)
            foreach(NAME stage_plan stage_director)
                add_executable(test_situation_${NAME} tests/situation/test_${NAME}.cpp)
                target_link_libraries(test_situation_${NAME} PRIVATE ergo_situation_stage ergo_gtest_main)
                add_test(NAME test_situation_${NAME} COMMAND test_situation_${NAME})
            endforeach()
        endif()
    endif()

    if(ERGO_BUILD_SITUATION_LINK AND NOT TARGET ergo_situation_stage)
        message(STATUS "ergo_situation_link: not built (no ergo_situation_stage)")
    elseif(ERGO_BUILD_SITUATION_LINK)
        add_library(ergo_situation_link
            src/situation/link.cpp
            src/situation/link_frames.cpp)
        target_include_directories(ergo_situation_link PUBLIC include)
        target_link_libraries(ergo_situation_link
            PUBLIC ergo_situation ergo_situation_stage PRIVATE ergo_common_ws)
        if(ERGO_BUILD_TESTS)
            add_executable(test_situation_link tests/situation/test_link.cpp)
            target_link_libraries(test_situation_link PRIVATE ergo_situation_link ergo_gtest_main)
            add_test(NAME test_situation_link COMMAND test_situation_link)
        endif()
    endif()

    if(ERGO_BUILD_SITUATION_TRACE)
        add_library(ergo_situation_trace
            src/situation/contained_write.cpp
            src/situation/json_text.cpp
            src/situation/trace_reader.cpp
            src/situation/trace_row.cpp
            src/situation/trace_writer.cpp)
        target_include_directories(ergo_situation_trace PUBLIC include)
        target_link_libraries(ergo_situation_trace PUBLIC ergo_situation)
        if(ERGO_BUILD_TESTS)
            add_executable(test_situation_trace tests/situation/test_trace.cpp)
            target_link_libraries(test_situation_trace PRIVATE ergo_situation_trace ergo_gtest_main)
            add_test(NAME test_situation_trace COMMAND test_situation_trace)
        endif()
    endif()

    if(ERGO_BUILD_SITUATION_OBSERVE AND NOT TARGET ergo_situation_trace)
        message(STATUS "ergo_situation_observe: not built (no ergo_situation_trace)")
    elseif(ERGO_BUILD_SITUATION_OBSERVE)
        add_library(ergo_situation_observe
            src/situation/analysis.cpp
            src/situation/analysis_config.cpp
            src/situation/analysis_files.cpp
            src/situation/analysis_report.cpp
            src/situation/asset_draft.cpp
            src/situation/boundary_answers.cpp
            src/situation/card_summary.cpp
            src/situation/condition_candidates.cpp
            src/situation/definition_draft.cpp
            src/situation/draft_text.cpp
            src/situation/drafts.cpp
            src/situation/observation.cpp
            src/situation/predicate.cpp
            src/situation/segment.cpp
            src/situation/timeline.cpp
            src/situation/vocabulary.cpp)
        target_include_directories(ergo_situation_observe PUBLIC include)
        target_link_libraries(ergo_situation_observe PUBLIC ergo_situation ergo_situation_trace)
        add_executable(ergo_situation_cli
            tools/situation_cli/cli_args.cpp
            tools/situation_cli/main.cpp)
        target_link_libraries(ergo_situation_cli PRIVATE ergo_situation_observe)
        # Where --check finds its example when no --root is given. In the binary only.
        target_compile_definitions(ergo_situation_cli PRIVATE
            "ERGO_SITUATION_CLI_EXAMPLE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/examples/situation_observe/data\"")
        if(MSVC)
            target_compile_options(ergo_situation_observe PRIVATE /utf-8)
            target_compile_options(ergo_situation_cli PRIVATE /utf-8)
        endif()
        if(ERGO_BUILD_TESTS)
            foreach(NAME observation segment condition_candidates drafts analysis)
                add_executable(test_situation_${NAME} tests/situation/test_${NAME}.cpp)
                target_link_libraries(test_situation_${NAME} PRIVATE ergo_situation_observe ergo_gtest_main)
                if(MSVC)
                    target_compile_options(test_situation_${NAME} PRIVATE /utf-8)
                endif()
                add_test(NAME test_situation_${NAME} COMMAND test_situation_${NAME})
            endforeach()
            add_test(NAME situation_cli_check COMMAND ergo_situation_cli --check)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_hot_reload — game logic module swap at a tick boundary + live config (opt-in, spec/module/hot_reload.md)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_HOT_RELOAD)
    add_library(ergo_hot_reload STATIC
        src/hot_reload/module_check.cpp
        src/hot_reload/dynamic_library.cpp
        src/hot_reload/loaded_module.cpp
        src/hot_reload/hot_module_host.cpp
        src/hot_reload/file_watch.cpp
        src/hot_reload/config_store.cpp)
    target_include_directories(ergo_hot_reload PUBLIC include)
    target_link_libraries(ergo_hot_reload PUBLIC ergo_common ${CMAKE_DL_LIBS})
    if(MSVC)
        target_compile_options(ergo_hot_reload PUBLIC /utf-8)
    endif()
    include(ErgoHotModule)  # ergo_add_hot_module()

    if(ERGO_BUILD_TESTS)
        foreach(NAME module_check file_watch config_store)
            add_executable(test_hot_reload_${NAME} tests/hot_reload/test_${NAME}.cpp)
            target_link_libraries(test_hot_reload_${NAME} PRIVATE ergo_hot_reload ergo_gtest_main)
            add_test(NAME test_hot_reload_${NAME} COMMAND test_hot_reload_${NAME})
        endforeach()

        # Fixture modules: one source, built as a well-formed v1 / v2 and as each kind of refusal.
        set(_ergo_hot_fixture_dir "${CMAKE_CURRENT_BINARY_DIR}/hot_reload_fixtures")
        foreach(_variant v1 v2 bad_size bad_align bad_abi no_entry)
            set(_fx ergo_hot_fixture_${_variant})
            ergo_add_hot_module(${_fx} SOURCES tests/hot_reload/fixtures/counter_module.cpp
                OUTPUT_DIRECTORY "${_ergo_hot_fixture_dir}")
            string(TOUPPER "${_variant}" _variant_upper)
            target_compile_definitions(${_fx} PRIVATE ERGO_HOT_FIXTURE_${_variant_upper}=1)
            target_include_directories(${_fx} PRIVATE tests/hot_reload/fixtures)
        endforeach()
        add_executable(test_hot_reload_host tests/hot_reload/test_hot_module_host.cpp)
        target_include_directories(test_hot_reload_host PRIVATE tests/hot_reload/fixtures)
        target_link_libraries(test_hot_reload_host PRIVATE ergo_hot_reload ergo_gtest_main)
        foreach(_variant v1 v2 bad_size bad_align bad_abi no_entry)
            string(TOUPPER "${_variant}" _variant_upper)
            add_dependencies(test_hot_reload_host ergo_hot_fixture_${_variant})
            target_compile_definitions(test_hot_reload_host PRIVATE
                "ERGO_HOT_FIXTURE_${_variant_upper}_PATH=\"$<TARGET_FILE:ergo_hot_fixture_${_variant}>\"")
        endforeach()
        add_test(NAME test_hot_reload_host COMMAND test_hot_reload_host)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_scenario — scenario record (ergo-scenario-v1) + replay verification (opt-in, spec/module/scenario.md)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_SCENARIO)
    add_library(ergo_scenario STATIC
        src/scenario/input_ring.cpp
        src/scenario/json_text.cpp
        src/scenario/scenario_writer.cpp
        src/scenario/scenario_reader.cpp
        src/scenario/recorder.cpp
        src/scenario/replay.cpp
        src/scenario/replay_result_json.cpp)
    target_include_directories(ergo_scenario PUBLIC include)
    target_link_libraries(ergo_scenario PUBLIC ergo_common)
    if(MSVC)
        target_compile_options(ergo_scenario PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME input_ring json replay)
            add_executable(test_scenario_${NAME} tests/scenario/test_${NAME}.cpp)
            target_link_libraries(test_scenario_${NAME} PRIVATE ergo_scenario ergo_gtest_main)
            add_test(NAME test_scenario_${NAME} COMMAND test_scenario_${NAME})
        endforeach()

        # The landing game (physics / audio / visual / score) and its recorded session: the regression test
        # LandingSync_OneTickShift_AudioVisualScore, and the tool that re-records the golden scenario.
        add_library(scenario_landing_fixture STATIC
            tests/scenario/landing/landing_physics.cpp
            tests/scenario/landing/landing_game.cpp
            tests/scenario/landing/landing_session.cpp)
        target_link_libraries(scenario_landing_fixture PUBLIC ergo_scenario)
        add_executable(scenario_landing_record tests/scenario/landing/record_landing_scenario.cpp)
        target_link_libraries(scenario_landing_record PRIVATE scenario_landing_fixture)
        add_executable(test_scenario_landing_sync tests/scenario/test_landing_sync.cpp)
        target_include_directories(test_scenario_landing_sync PRIVATE tests/scenario)
        target_link_libraries(test_scenario_landing_sync PRIVATE scenario_landing_fixture ergo_gtest_main)
        target_compile_definitions(test_scenario_landing_sync PRIVATE
            "ERGO_SCENARIO_LANDING_GOLDEN=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/scenario/data/landing_sync.scenario.json\"")
        add_test(NAME test_scenario_landing_sync COMMAND test_scenario_landing_sync)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_live_review — live review core (spec/feature/module/live_review.md). No graphics / window / Tela / curl
# and no exceptions (EG-LR-7): builds in ERGO_MODULE_SET=mechanics and with Emscripten. ergo_live_review_http
# (the curl ITransport) only when ergo_http exists.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_LIVE_REVIEW)
    if(NOT TARGET ergo_world_time OR NOT TARGET ergo_io)
        message(FATAL_ERROR
            "ERGO_BUILD_LIVE_REVIEW=ON needs ergo_world_time and ergo_io (ERGO_BUILD_WORLD_TIME / ERGO_BUILD_IO). "
            "No silent fallback.")
    endif()
    add_library(ergo_live_review STATIC
        src/live_review/json_writer.cpp
        src/live_review/text.cpp
        src/live_review/identity.cpp
        src/live_review/payload.cpp
        src/live_review/stroke.cpp
        src/live_review/endpoint.cpp
        src/live_review/outbox.cpp
        src/live_review/task_runner.cpp
        src/live_review/world_time_pause.cpp
        src/live_review/image_ops.cpp
        src/live_review/pause_control.cpp
        src/live_review/shot_book.cpp
        src/live_review/layout_book.cpp
        src/live_review/sender.cpp
        src/live_review/shot_encoding.cpp
        src/live_review/session.cpp
        src/live_review/session_marks.cpp
        src/live_review/session_layout.cpp
        src/live_review/session_submit.cpp
        src/live_review/bridge.cpp
        src/live_review/c_bridge.cpp)
    target_include_directories(ergo_live_review PUBLIC include)
    target_link_libraries(ergo_live_review PUBLIC ergo_world_time ergo_common ergo_io Threads::Threads)
    if(MSVC)
        target_compile_options(ergo_live_review PUBLIC /utf-8)
    endif()

    if(TARGET ergo_http)
        add_library(ergo_live_review_http STATIC src/live_review_http/http_transport.cpp)
        target_include_directories(ergo_live_review_http PUBLIC include)
        target_link_libraries(ergo_live_review_http PUBLIC ergo_live_review ergo_http)
        ergo_hardening_mark_network(ergo_live_review_http)
    else()
        message(STATUS "ergo_live_review_http: not built (ERGO_BUILD_HTTP=OFF, no curl)")
    endif()

    # ergo_live_review_input — IInputGate over ergo_input's InputSystem (§5.5). The core stays without ergo_input.
    if(TARGET ergo_input)
        add_library(ergo_live_review_input STATIC src/live_review_input/input_gate.cpp)
        target_include_directories(ergo_live_review_input PUBLIC include)
        target_link_libraries(ergo_live_review_input PUBLIC ergo_live_review ergo_input)
    else()
        message(STATUS "ergo_live_review_input: not built (no ergo_input)")
    endif()

    # ergo_live_review_ui — toolbar, redline tools, note editor, shot burner + JPEG (Tela Core / Raster, C++20
    # inside, C++17 public headers). ergo_live_review_surface — the UI painted on the CPU (Tela::Pictor) as a
    # premultiplied BGRA8 face. Tela comes from cmake/ErgoTela.cmake (the sibling ../Tela checkout by default);
    # without it neither is built and the configure goes on. They link Tela, so ergo_module_set_verify() does not
    # check them (EG-LR-7: only the core is in the mechanics guarantee).
    include(cmake/ErgoTela.cmake)
    ergo_add_tela(SIBLING)
    if(TARGET Tela::Core AND TARGET Tela::Raster)
        add_library(ergo_live_review_ui STATIC
            src/live_review_ui/review_ui.cpp
            src/live_review_ui/ui_actions.cpp
            src/live_review_ui/select_tool.cpp
            src/live_review_ui/stroke_tools.cpp
            src/live_review_ui/layout_tool.cpp
            src/live_review_ui/ui_model.cpp
            src/live_review_ui/ui_model_builder.cpp
            src/live_review_ui/ui_document.cpp
            src/live_review_ui/ui_text.cpp
            src/live_review_ui/clever_select.cpp
            src/live_review_ui/layout_handles.cpp
            src/live_review_ui/marks_geometry.cpp
            src/live_review_ui/tela_drawings.cpp
            src/live_review_ui/digit_glyphs.cpp
            src/live_review_ui/shot_encoder.cpp
            src/live_review_ui/jpeg_writer.cpp)
        target_include_directories(ergo_live_review_ui PUBLIC include PRIVATE src/live_review_ui)
        target_link_libraries(ergo_live_review_ui PUBLIC ergo_live_review PRIVATE Tela::Core Tela::Raster)
        if(TARGET Tela::Pictor)
            add_library(ergo_live_review_surface STATIC
                src/live_review_surface/surface.cpp
                src/live_review_surface/pictor_painter.cpp)
            target_include_directories(ergo_live_review_surface PUBLIC include PRIVATE src/live_review_ui src/live_review_surface)
            target_link_libraries(ergo_live_review_surface PUBLIC ergo_live_review_ui PRIVATE Tela::Core Tela::Pictor)
        else()
            message(STATUS "ergo_live_review_surface: not built (no Tela::Pictor: needs the pictor target and a Tela checkout, not the package hub's headless Tela)")
        endif()
    else()
        message(STATUS "ergo_live_review_ui / _surface: not built (no Tela: set ERGO_TELA_SOURCE_DIR or check out Tela next to Ergo)")
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME payload outbox session layout c_bridge stroke)
            add_executable(test_live_review_${NAME} tests/live_review/test_${NAME}.cpp)
            target_include_directories(test_live_review_${NAME} PRIVATE tests/live_review)
            target_link_libraries(test_live_review_${NAME} PRIVATE ergo_live_review ergo_gtest_main)
            target_compile_definitions(test_live_review_${NAME} PRIVATE
                "ERGO_LIVE_REVIEW_TEST_DATA=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/live_review/data\""
                "ERGO_LIVE_REVIEW_TEST_TMP=\"${CMAKE_CURRENT_BINARY_DIR}/live_review_test_tmp\"")
            add_test(NAME test_live_review_${NAME} COMMAND test_live_review_${NAME})
        endforeach()
        if(TARGET ergo_live_review_http)
            add_executable(test_live_review_http tests/live_review/test_http_transport.cpp)
            target_link_libraries(test_live_review_http PRIVATE ergo_live_review_http ergo_gtest_main)
            add_test(NAME test_live_review_http COMMAND test_live_review_http)
        endif()
        if(TARGET ergo_live_review_input)
            add_executable(test_live_review_input_gate tests/live_review/test_input_gate.cpp)
            target_link_libraries(test_live_review_input_gate PRIVATE ergo_live_review_input ergo_gtest_main)
            add_test(NAME test_live_review_input_gate COMMAND test_live_review_input_gate)
        endif()
        if(TARGET ergo_live_review_ui)
            # Window-free: the UI is driven through ReviewUi's input and read back through its model and elements.
            foreach(NAME ui_input ui_tools shot_burn jpeg_writer)
                add_executable(test_live_review_${NAME} tests/live_review/test_${NAME}.cpp)
                target_include_directories(test_live_review_${NAME} PRIVATE tests/live_review src/live_review_ui)
                target_link_libraries(test_live_review_${NAME} PRIVATE ergo_live_review_ui Tela::Core Tela::Raster ergo_gtest_main)
                target_compile_definitions(test_live_review_${NAME} PRIVATE
                    "ERGO_LIVE_REVIEW_TEST_DATA=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/live_review/data\""
                    "ERGO_LIVE_REVIEW_TEST_TMP=\"${CMAKE_CURRENT_BINARY_DIR}/live_review_test_tmp\"")
                add_test(NAME test_live_review_${NAME} COMMAND test_live_review_${NAME})
            endforeach()
            # The surface's repaint rule and failure handling with test painters (no Pictor needed): surface.cpp is
            # compiled into the test, which supplies make_pictor_painter.
            add_executable(test_live_review_surface tests/live_review/test_surface.cpp src/live_review_surface/surface.cpp)
            target_include_directories(test_live_review_surface PRIVATE tests/live_review src/live_review_ui src/live_review_surface)
            target_link_libraries(test_live_review_surface PRIVATE ergo_live_review_ui Tela::Core ergo_gtest_main)
            target_compile_definitions(test_live_review_surface PRIVATE
                "ERGO_LIVE_REVIEW_TEST_TMP=\"${CMAKE_CURRENT_BINARY_DIR}/live_review_test_tmp\"")
            add_test(NAME test_live_review_surface COMMAND test_live_review_surface)
        endif()
        if(TARGET ergo_live_review_surface)
            add_executable(test_live_review_surface_font tests/live_review/test_surface_font.cpp)
            target_include_directories(test_live_review_surface_font PRIVATE tests/live_review)
            target_link_libraries(test_live_review_surface_font PRIVATE ergo_live_review_surface ergo_gtest_main)
            target_compile_definitions(test_live_review_surface_font PRIVATE
                "ERGO_LIVE_REVIEW_TEST_TMP=\"${CMAKE_CURRENT_BINARY_DIR}/live_review_test_tmp\"")
            add_test(NAME test_live_review_surface_font COMMAND test_live_review_surface_font)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_score — score counter + combo multiplier (game-lexicon: score-system)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_SCORE)
    add_library(ergo_score STATIC src/score/score.cpp)
    target_include_directories(ergo_score PUBLIC include)
    if(MSVC)
        target_compile_options(ergo_score PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_score tests/score/test_score.cpp)
        target_link_libraries(test_score PRIVATE ergo_score ergo_gtest_main)
        add_test(NAME test_score COMMAND test_score)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_combo_counter — successive-success counter (game-lexicon: combo-counter)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_COMBO_COUNTER)
    add_library(ergo_combo_counter STATIC src/combo_counter/combo_counter.cpp)
    target_include_directories(ergo_combo_counter PUBLIC include)
    if(MSVC)
        target_compile_options(ergo_combo_counter PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_combo_counter tests/combo_counter/test_combo_counter.cpp)
        target_link_libraries(test_combo_counter PRIVATE ergo_combo_counter ergo_gtest_main)
        add_test(NAME test_combo_counter COMMAND test_combo_counter)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_timing_judge — rhythm timing window classifier (game-lexicon: timing-judge)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_TIMING_JUDGE)
    add_library(ergo_timing_judge STATIC src/timing_judge/timing_judge.cpp)
    target_include_directories(ergo_timing_judge PUBLIC include)
    if(MSVC)
        target_compile_options(ergo_timing_judge PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_timing_judge tests/timing_judge/test_timing_judge.cpp)
        target_link_libraries(test_timing_judge PRIVATE ergo_timing_judge ergo_gtest_main)
        add_test(NAME test_timing_judge COMMAND test_timing_judge)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_character — TCC-style character controller (Brain/Check/Control/Effect)
# 思想の出典: unity3d-jp/Project_TCC。エンジン非依存 (最下層、依存なし)。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_CHARACTER)
    add_library(ergo_character STATIC
        src/character/brain.cpp
        src/character/transform_brain.cpp
        src/character/move_manager.cpp
        src/character/turn_manager.cpp
        src/character/effect_manager.cpp
        src/character/update_component_manager.cpp
        src/character/move_control.cpp
        src/character/gravity.cpp
        src/character/extra_force.cpp
    )
    target_include_directories(ergo_character PUBLIC include)
    if(MSVC)
        target_compile_options(ergo_character PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_character_brain test_character_components)
            add_executable(${NAME} tests/character/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_character ergo_gtest_main)
            if(MSVC)
                target_compile_options(${NAME} PRIVATE /utf-8)
            endif()
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_ui_kit — retained-mode UI component framework (XD-style)
# コンポーネントツリー + auto-layout/constraints + 描画リスト生成。
# 描画は Pictor UIRenderer、 入力/アニメは ergo_ui_kit (P3/P4)。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_UI_KIT)
    add_library(ergo_ui_kit STATIC
        src/ui_kit/ui_kit.cpp
        src/ui_kit/rect_overrides.cpp
    )
    target_include_directories(ergo_ui_kit PUBLIC include)
    target_link_libraries(ergo_ui_kit PUBLIC ergo_common ergo_io)
    if(MSVC)
        target_compile_options(ergo_ui_kit PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_ui_kit tests/ui_kit/test_ui_kit.cpp)
        target_link_libraries(test_ui_kit PRIVATE ergo_ui_kit ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_ui_kit PRIVATE /utf-8)
        endif()
        add_test(NAME test_ui_kit COMMAND test_ui_kit)
        add_executable(test_ui_kit_overrides tests/ui_kit/test_ui_kit_overrides.cpp)
        target_link_libraries(test_ui_kit_overrides PRIVATE ergo_ui_kit ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_ui_kit_overrides PRIVATE /utf-8)
        endif()
        add_test(NAME test_ui_kit_overrides COMMAND test_ui_kit_overrides)
    endif()
endif()

# ---------------------------------------------------------------------------
# Ergo Studio (native) — spec/plan/2026-11-05-ergo-studio-native.md
#   ergo_studio_net     : the HTTP / WebSocket contract types (and the old loopback server, still used by
#                         the terpsichore plugin's own command server until stage 5)
#   ergo_studio_ingress : the entrance check of the two gates and the loopback-only operations (no sockets)
#   ergo_studio_host    : plugin host on top of the contract (no GPU)
#   ergo_studio_web     : the Studio's web server on Portus C++ (cmake/ErgoStudioPortus.cmake)
# ---------------------------------------------------------------------------
if(ERGO_BUILD_STUDIO)
    add_library(ergo_studio_net STATIC
        src/studio/net/codec.cpp
        src/studio/net/http_message.cpp
        src/studio/net/http_parser.cpp
        src/studio/net/request_guard.cpp
        src/studio/net/server.cpp
        src/studio/net/socket.cpp
        src/studio/net/ws_frame.cpp
    )
    target_include_directories(ergo_studio_net PUBLIC include)
    target_link_libraries(ergo_studio_net PUBLIC Threads::Threads)
    ergo_hardening_mark_network(ergo_studio_net)
    if(WIN32)
        target_link_libraries(ergo_studio_net PUBLIC ws2_32)
    endif()
    if(MSVC)
        target_compile_options(ergo_studio_net PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_studio_net tests/studio/test_studio_net.cpp tests/studio/test_studio_net_limits.cpp)
        target_link_libraries(test_studio_net PRIVATE ergo_studio_net ergo_common_ws ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_studio_net PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_net COMMAND test_studio_net)
    endif()

    # ergo_studio_ingress : which requests each gate lets in, and what the remote gate refuses
    # (spec/feature/tool/ergo.md "口と入口") — no sockets, no Portus
    add_library(ergo_studio_ingress STATIC
        src/studio/ingress/entrance.cpp
        src/studio/ingress/remote_scope.cpp
    )
    target_include_directories(ergo_studio_ingress PUBLIC include)
    target_link_libraries(ergo_studio_ingress PUBLIC ergo_studio_net)
    if(MSVC)
        target_compile_options(ergo_studio_ingress PRIVATE /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_studio_ingress tests/studio/test_studio_ingress.cpp)
        target_link_libraries(test_studio_ingress PRIVATE ergo_studio_ingress ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_studio_ingress PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_ingress COMMAND test_studio_ingress)
    endif()

    # ergo_studio_host : plugin contract, loading, health, request routing (no GPU)
    add_library(ergo_studio_host STATIC
        src/studio/host/abi_plugin.cpp
        src/studio/host/data_table.cpp
        src/studio/host/dynamic_library.cpp
        src/studio/host/external_loader.cpp
        src/studio/host/health_report.cpp
        src/studio/host/plugin_host.cpp
        src/studio/host/plugin_id.cpp
        src/studio/host/plugin_loader.cpp
        src/studio/host/usage_hint.cpp
    )
    target_include_directories(ergo_studio_host PUBLIC include)
    target_link_libraries(ergo_studio_host PUBLIC ergo_studio_net ergo_common ${CMAKE_DL_LIBS})
    ergo_hardening_mark_network(ergo_studio_host)
    if(MSVC)
        target_compile_options(ergo_studio_host PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_studio_host tests/studio/test_studio_host.cpp)
        target_link_libraries(test_studio_host PRIVATE ergo_studio_host ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_studio_host PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_host COMMAND test_studio_host)

        # A plain-C pack proves the ABI needs no C++ on the plugin side.
        enable_language(C)
        add_library(ergo_studio_echo_pack MODULE tests/studio/fixtures/echo_pack.c)
        target_include_directories(ergo_studio_echo_pack PRIVATE include)
        set_target_properties(ergo_studio_echo_pack PROPERTIES PREFIX "")
        add_executable(test_studio_external tests/studio/test_studio_external.cpp)
        target_link_libraries(test_studio_external PRIVATE ergo_studio_host ergo_gtest_main)
        add_dependencies(test_studio_external ergo_studio_echo_pack)
        if(MSVC)
            target_compile_options(test_studio_external PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_external COMMAND test_studio_external)
        # The built pack's path reaches the test through its environment (a path
        # cannot be a compile definition in Praesidium's analysis configuration).
        set_tests_properties(test_studio_external PROPERTIES
            ENVIRONMENT "ERGO_TEST_ECHO_PACK=$<TARGET_FILE:ergo_studio_echo_pack>")
    endif()

    # ergo_studio_project : the launcher's model — recent projects (recent_projects.json), the open project,
    # project style detection, the /api/launcher/* routes and the remote dev server's lifecycle (no GPU,
    # no sockets; spec/plan/2026-11-23-studio-launcher-and-devserver.md, A / B)
    add_library(ergo_studio_project STATIC
        src/studio/project/dev_server.cpp
        src/studio/project/domain.cpp
        src/studio/project/intake.cpp
        src/studio/project/launcher.cpp
        src/studio/project/launcher_routes.cpp
        src/studio/project/open_project.cpp
        src/studio/project/project_catalog.cpp
        src/studio/project/project_plugins.cpp
        src/studio/project/project_style.cpp
        src/studio/project/recent_projects.cpp
    )
    target_include_directories(ergo_studio_project PUBLIC include)
    target_link_libraries(ergo_studio_project PUBLIC ergo_studio_net ergo_common)
    if(MSVC)
        target_compile_options(ergo_studio_project PRIVATE /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_studio_project tests/studio/test_studio_project.cpp)
        target_link_libraries(test_studio_project PRIVATE ergo_studio_project ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_studio_project PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_project COMMAND test_studio_project)
        # Domains and the open project's plugin set (spec/feature/tool/domains.md).
        add_executable(test_studio_domains tests/studio/test_studio_domains.cpp)
        target_link_libraries(test_studio_domains PRIVATE ergo_studio_project ergo_studio_host ergo_gtest_main)
        target_compile_definitions(test_studio_domains PRIVATE
            ERGO_STUDIO_DOMAINS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tools/studio/domains")
        if(MSVC)
            target_compile_options(test_studio_domains PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_domains COMMAND test_studio_domains)
    endif()

    # ergo_studio_web : the Studio's web server on Portus C++ — two gates (local / remote), the route
    # table, body limits, the masked access log (spec/feature/tool/ergo.md "Web サーバ"). Portus stays
    # PRIVATE: the public headers speak the net:: contract only.
    include(cmake/ErgoStudioPortus.cmake)
    ergo_studio_add_portus()
    if(ERGO_STUDIO_HAS_PORTUS)
        find_path(ERGO_LORICA_INCLUDE_DIR lorica/input_budget.hpp HINTS "${PROJECT_SOURCE_DIR}/../Lorica/include" REQUIRED)
        get_target_property(_ergo_portus_dir portus SOURCE_DIR)
        add_library(ergo_studio_registry STATIC
            src/studio/registry/canonical.cpp
            src/studio/registry/fetch.cpp
            src/studio/registry/portus_transport.cpp
            src/studio/registry/signature.cpp
            src/studio/registry/trust.cpp)
        target_include_directories(ergo_studio_registry PUBLIC include PRIVATE
            "${ERGO_LORICA_INCLUDE_DIR}" "${_ergo_portus_dir}/src/net")
        target_link_libraries(ergo_studio_registry PUBLIC portus::portus)
        if(MSVC)
            target_compile_options(ergo_studio_registry PRIVATE /utf-8)
        endif()
        add_library(ergo_studio_web STATIC
            src/studio/web/connection.cpp
            src/studio/web/head_request.cpp
            src/studio/web/listener.cpp
            src/studio/web/log_bridge.cpp
            src/studio/web/request_pipeline.cpp
            src/studio/web/route_table.cpp
            src/studio/web/web_server.cpp
            src/studio/web/wire.cpp
            src/studio/web/ws_session.cpp
        )
        target_include_directories(ergo_studio_web PUBLIC include)
        target_link_libraries(ergo_studio_web PUBLIC ergo_studio_ingress ergo_studio_project ergo_studio_net ergo_common
                                              PRIVATE portus::portus)
        if(MSVC)
            target_compile_options(ergo_studio_web PRIVATE /utf-8)
        endif()
        if(ERGO_BUILD_TESTS)
            add_executable(test_studio_web_server tests/studio/test_studio_web_server.cpp)
            target_link_libraries(test_studio_web_server PRIVATE ergo_studio_web portus::portus ergo_common_ws ergo_gtest_main)
            if(MSVC)
                target_compile_options(test_studio_web_server PRIVATE /utf-8)
            endif()
            add_test(NAME test_studio_web_server COMMAND test_studio_web_server)
        endif()
    endif()

    # ergo_studio_ui : the Studio's UI as ViewNode trees (tabs, overview, views) and their ui_kit
    # drawing (the built-in window of a build without Tela) — no GPU
    if(TARGET ergo_ui_kit)
        add_library(ergo_studio_ui STATIC
            src/studio/ui/launcher_view.cpp
            src/studio/ui/studio_app.cpp
            src/studio/ui/studio_pages.cpp
            src/studio/ui/ui_kit_emitter.cpp
            src/studio/ui/view_builder.cpp
        )
        target_include_directories(ergo_studio_ui PUBLIC include)
        target_link_libraries(ergo_studio_ui PUBLIC ergo_studio_host ergo_studio_project ergo_ui_kit)
        if(MSVC)
            target_compile_options(ergo_studio_ui PRIVATE /utf-8)
        endif()
        if(ERGO_BUILD_TESTS)
            add_executable(test_studio_ui tests/studio/test_studio_ui.cpp)
            target_link_libraries(test_studio_ui PRIVATE ergo_studio_ui ergo_gtest_main)
            if(MSVC)
                target_compile_options(test_studio_ui PRIVATE /utf-8)
            endif()
            add_test(NAME test_studio_ui COMMAND test_studio_ui)
        endif()
    endif()

    # ergo_studio_tela : the Studio's UI as one Tela declaration, a tela::Runtime per screen and the
    # browser shell (GET /shell/, WS /shell/ws) — no GPU (spec/feature/tool/shell.md).
    # ERGO_TELA_SOURCE_DIR = a Tela checkout (cmake/ErgoTela.cmake, shared with ergo_live_review_ui); empty = no Tela
    # unless the package hub or ERGO_BUILD_LIVE_REVIEW (the sibling ../Tela) already brought one.
    include(cmake/ErgoTela.cmake)
    ergo_add_tela()
    if(TARGET ergo_studio_ui AND TARGET Tela::Web AND ERGO_TELA_WEB_JS)
        add_library(ergo_studio_tela STATIC
            src/studio/tela/browser_screens.cpp
            src/studio/tela/screen_hub.cpp
            src/studio/tela/shell_routes.cpp
            src/studio/tela/studio_declaration.cpp
            src/studio/tela/tela_emitter.cpp
        )
        target_include_directories(ergo_studio_tela PUBLIC include)
        target_link_libraries(ergo_studio_tela PUBLIC ergo_studio_ui ergo_studio_net Tela::Web)
        target_compile_features(ergo_studio_tela PUBLIC cxx_std_20)
        include(cmake/ErgoEmbedText.cmake)
        ergo_embed_text(ergo_studio_tela ergo_shell_index_html src/studio/tela/page/index.html)
        ergo_embed_text(ergo_studio_tela ergo_shell_js src/studio/tela/page/shell.js)
        ergo_embed_text(ergo_studio_tela ergo_tela_js "${ERGO_TELA_WEB_JS}")
        if(MSVC)
            target_compile_options(ergo_studio_tela PRIVATE /utf-8)
        endif()
    endif()

    # ergo_studio_platform : outgoing HTTP(S), OS credential storage, processes, clipboard. Windows uses the OS
    # (WinHTTP, Credential Manager, ...). Elsewhere HTTP(S) is libcurl when the managed curl is built
    # (-DERGO_WITH_CURL=ON; TLS from its backend, OpenSSL on Linux) and an explicit "not available in this build"
    # error otherwise; the credential store, process runner and clipboard report "unsupported" (no other path).
    if(WIN32)
        add_library(ergo_studio_platform STATIC
            src/studio/platform/line_splitter.cpp
            src/studio/platform/process_quote.cpp
            src/studio/platform/sha256.cpp
            src/studio/platform/url_encode.cpp
            src/studio/platform/win_clipboard.cpp
            src/studio/platform/win_command.cpp
            src/studio/platform/win_credential_store.cpp
            src/studio/platform/win_live_process.cpp
            src/studio/platform/win_process_runner.cpp
            src/studio/platform/winhttp_client.cpp
        )
        target_link_libraries(ergo_studio_platform PRIVATE winhttp advapi32 user32)
    else()
        add_library(ergo_studio_platform STATIC
            src/studio/platform/http_request_check.cpp
            src/studio/platform/line_splitter.cpp
            src/studio/platform/process_quote.cpp
            src/studio/platform/sha256.cpp
            src/studio/platform/unsupported_platform.cpp
            src/studio/platform/url_encode.cpp
        )
        if(TARGET CURL::libcurl)
            target_sources(ergo_studio_platform PRIVATE src/studio/platform/curl_http_client.cpp)
            target_link_libraries(ergo_studio_platform PRIVATE CURL::libcurl)
            message(STATUS "ergo_studio_platform: HTTP(S) through the managed libcurl")
        else()
            target_sources(ergo_studio_platform PRIVATE src/studio/platform/unsupported_http_client.cpp)
            message(STATUS "ergo_studio_platform: no HTTP client in this build (configure with -DERGO_WITH_CURL=ON for one)")
        endif()
        if(ERGO_BUILD_TESTS)
            # The libcurl backend's request checks (always) and, with libcurl, loopback requests to the
            # Studio's own server.
            add_executable(test_studio_platform_http tests/studio/test_studio_platform_http.cpp)
            target_include_directories(test_studio_platform_http PRIVATE src/studio/platform)
            target_link_libraries(test_studio_platform_http PRIVATE ergo_studio_platform ergo_studio_net ergo_gtest_main)
            if(TARGET CURL::libcurl)
                target_compile_definitions(test_studio_platform_http PRIVATE ERGO_STUDIO_TEST_CURL=1)
            endif()
            add_test(NAME test_studio_platform_http COMMAND test_studio_platform_http)
        endif()
    endif()
    target_include_directories(ergo_studio_platform PUBLIC include)
    ergo_hardening_mark_network(ergo_studio_platform)
    if(MSVC)
        target_compile_options(ergo_studio_platform PRIVATE /utf-8)
    endif()

    # ergo_studio_plugins : built-in plugins' logic and wiring (no GPU; views live in the shell)
    add_library(ergo_studio_plugins STATIC
        tools/studio/plugins/common/claude_cli.cpp
        tools/studio/plugins/common/client_set.cpp
        tools/studio/plugins/common/file_io.cpp
        tools/studio/plugins/common/json_pretty.cpp
        tools/studio/plugins/common/json_util.cpp
        tools/studio/plugins/common/latest_blob_plugin.cpp
        tools/studio/plugins/common/launcher_profiles.cpp
        tools/studio/plugins/common/mutation_guard.cpp
        tools/studio/plugins/common/profile_source.cpp
        tools/studio/plugins/common/safe_path.cpp
        tools/studio/plugins/lesson/demo_apply.cpp
        tools/studio/plugins/lesson/lesson_client.cpp
        tools/studio/plugins/lesson/lesson_link.cpp
        tools/studio/plugins/lesson/lesson_plugin.cpp
        tools/studio/plugins/lesson/lesson_protocol.cpp
        tools/studio/plugins/lesson/lesson_routes.cpp
        tools/studio/plugins/lesson/lesson_session.cpp
        tools/studio/plugins/lesson/lesson_shown_json.cpp
        tools/studio/plugins/lesson/step_check.cpp
        tools/studio/plugins/log/line_ring.cpp
        tools/studio/plugins/log/lines_query.cpp
        tools/studio/plugins/log/log_apps.cpp
        tools/studio/plugins/log/log_plugin.cpp
        tools/studio/plugins/log/log_protocol.cpp
        tools/studio/plugins/musa_melpomene/github_api.cpp
        tools/studio/plugins/musa_melpomene/melpomene_config.cpp
        tools/studio/plugins/musa_melpomene/melpomene_models.cpp
        tools/studio/plugins/musa_melpomene/melpomene_plugin.cpp
        tools/studio/plugins/musa_melpomene/notification_tracker.cpp
        tools/studio/plugins/musa_melpomene/ticket_cache.cpp
        tools/studio/plugins/musa_terpsichore/command_api.cpp
        tools/studio/plugins/musa_terpsichore/terpsichore_config.cpp
        tools/studio/plugins/musa_terpsichore/terpsichore_plugin.cpp
        tools/studio/plugins/musa_thaleia/document_browser.cpp
        tools/studio/plugins/musa_thaleia/markdown_block.cpp
        tools/studio/plugins/musa_thaleia/markdown_inline.cpp
        tools/studio/plugins/musa_thaleia/markdown_json.cpp
        tools/studio/plugins/musa_thaleia/thaleia_plugin.cpp
        tools/studio/plugins/particle/particle_plugin.cpp
        tools/studio/plugins/particle/particle_schema.cpp
        tools/studio/plugins/pictor_perf/pictor_perf_plugin.cpp
        tools/studio/plugins/profile/profile_plugin.cpp
        tools/studio/plugins/render_pipeline/profile_fields.cpp
        tools/studio/plugins/render_pipeline/profile_schema.cpp
        tools/studio/plugins/render_pipeline/profile_store.cpp
        tools/studio/plugins/render_pipeline/render_pipeline_plugin.cpp
        tools/studio/plugins/rive/rive_plugin.cpp
        tools/studio/plugins/scene_editor/parse_scene.cpp
        tools/studio/plugins/scene_editor/praeforma_scene_source.cpp
        tools/studio/plugins/scene_editor/scene_editor_plugin.cpp
        tools/studio/plugins/scene_editor/scene_info.cpp
        tools/studio/plugins/sonus/sonus_config.cpp
        tools/studio/plugins/studio/actio_client.cpp
        tools/studio/plugins/studio/breviarium_client.cpp
        tools/studio/plugins/studio/concordia_client.cpp
        tools/studio/plugins/studio/connection_map.cpp
        tools/studio/plugins/studio/curare_client.cpp
        tools/studio/plugins/studio/delegation_request.cpp
        tools/studio/plugins/studio/endpoints.cpp
        tools/studio/plugins/studio/git_client.cpp
        tools/studio/plugins/studio/plugin_installer.cpp
        tools/studio/plugins/studio/plugin_ledger.cpp
        tools/studio/plugins/studio/plugin_source.cpp
        tools/studio/plugins/studio/resource_download.cpp
        tools/studio/plugins/studio/resource_sync.cpp
        tools/studio/plugins/studio/revisor_client.cpp
        tools/studio/plugins/studio/service_call.cpp
        tools/studio/plugins/studio/source_sync.cpp
        tools/studio/plugins/studio/studio_config.cpp
        tools/studio/plugins/studio/studio_plugin.cpp
        tools/studio/plugins/studio/studio_routes_projects.cpp
        tools/studio/plugins/studio/studio_routes_sources.cpp
        tools/studio/plugins/studio/studio_routes_tasks.cpp
        tools/studio/plugins/ui_layout/ui_layout_plugin.cpp
        tools/studio/plugins/common/workspace_profiles.cpp
        tools/studio/plugins/assets/asset_catalog.cpp
        tools/studio/plugins/assets/assets_plugin.cpp
        tools/studio/plugins/web/web_plugin.cpp
        tools/studio/plugins/bgm_lab/bgm_lab_plugin.cpp
        tools/studio/plugins/sfx_lab/sfx_lab_plugin.cpp
        tools/studio/plugins/play/play_message.cpp
        tools/studio/plugins/play/play_plugin.cpp
        tools/studio/plugins/play/play_target.cpp
        tools/studio/plugins/play/target_log.cpp
        tools/studio/plugins/play/target_runner.cpp
        tools/studio/plugins/git/git_ops.cpp
        tools/studio/plugins/git/git_plugin.cpp
        tools/studio/plugins/services/services_plugin.cpp
        tools/studio/plugins/tables/table_store.cpp
        tools/studio/plugins/tables/tables_plugin.cpp
        tools/studio/plugins/tuning/tuning_plugin.cpp
        tools/studio/plugins/tuning/tuning_store.cpp
        tools/studio/plugins/lookdev/lookdev_plugin.cpp
        tools/studio/plugins/lookdev/lookdev_post.cpp
        tools/studio/plugins/lookdev/lookdev_store.cpp
        tools/studio/plugins/asset_import/pose_camera.cpp
        tools/studio/plugins/asset_import/face_feature.cpp
        tools/studio/plugins/asset_import/glb_preview.cpp
        tools/studio/plugins/asset_import/formula_wireframe.cpp
        tools/studio/plugins/variable/variable_plugin.cpp
        tools/studio/plugins/variable/variable_registry.cpp
        tools/studio/plugins/visus/visus_plugin.cpp
        tools/studio/plugins/vfx_breed/breed_direction.cpp
        tools/studio/plugins/vfx_breed/breed_genes.cpp
        tools/studio/plugins/vfx_breed/breed_genome.cpp
        tools/studio/plugins/vfx_breed/breed_ops.cpp
        tools/studio/plugins/vfx_breed/breed_request.cpp
        tools/studio/plugins/vfx_breed/breed_rng.cpp
        tools/studio/plugins/vfx_breed/vfx_breed_plugin.cpp
        tools/studio/plugins/vfx_suggest/ks_export.cpp
        tools/studio/plugins/vfx_suggest/vfx_catalog.cpp
        tools/studio/plugins/vfx_suggest/vfx_prompt.cpp
        tools/studio/plugins/vfx_suggest/vfx_sanitize.cpp
        tools/studio/plugins/vfx_suggest/vfx_suggest_plugin.cpp
        tools/studio/plugins/visus/visus_store.cpp
    )
    target_include_directories(ergo_studio_plugins PUBLIC tools/studio)
    include(cmake/ErgoEmbedText.cmake)
    ergo_embed_text(ergo_studio_plugins ergo_vfx_catalog_json tools/studio/plugins/vfx_suggest/catalog.json)
    # The web page (spec/feature/tool/web.md) ships inside the executable.
    ergo_embed_text(ergo_studio_plugins ergo_web_index_html tools/studio/plugins/web/page/index.html)
    ergo_embed_text(ergo_studio_plugins ergo_web_scene_js tools/studio/plugins/web/page/scene.js)
    ergo_embed_text(ergo_studio_plugins ergo_web_app_js tools/studio/plugins/web/page/app.js)
    ergo_embed_text(ergo_studio_plugins ergo_web_style_css tools/studio/plugins/web/page/style.css)
    # The procedural sound effect lab (spec/feature/tool/sfx_lab.md) ships inside the executable too.
    ergo_embed_text(ergo_studio_plugins ergo_sfx_lab_index_html tools/studio/plugins/sfx_lab/page/index.html)
    ergo_embed_text(ergo_studio_plugins ergo_sfx_lab_dsp_js tools/studio/plugins/sfx_lab/page/dsp.js)
    ergo_embed_text(ergo_studio_plugins ergo_sfx_lab_app_js tools/studio/plugins/sfx_lab/page/app.js)
    ergo_embed_text(ergo_studio_plugins ergo_sfx_lab_lab_css tools/studio/plugins/sfx_lab/page/lab.css)
    # The BGM lab (spec/feature/tool/bgm_lab.md); engine.js is the Sonus score player as WebAssembly.
    ergo_embed_text(ergo_studio_plugins ergo_bgm_lab_index_html tools/studio/plugins/bgm_lab/page/index.html)
    ergo_embed_text(ergo_studio_plugins ergo_bgm_lab_bgm_css tools/studio/plugins/bgm_lab/page/bgm.css)
    ergo_embed_text(ergo_studio_plugins ergo_bgm_lab_app_js tools/studio/plugins/bgm_lab/page/app.js)
    ergo_embed_text(ergo_studio_plugins ergo_bgm_lab_engine_js tools/studio/plugins/bgm_lab/page/engine.js)
    target_link_libraries(ergo_studio_plugins PUBLIC ergo_studio_host ergo_studio_platform ergo_studio_project)
    if(TARGET ergo_studio_registry)
        target_sources(ergo_studio_plugins PRIVATE
            tools/studio/plugins/studio/plugin_registry.cpp
            tools/studio/plugins/studio/studio_routes_registry.cpp)
        target_link_libraries(ergo_studio_plugins PUBLIC ergo_studio_registry)
        target_compile_definitions(ergo_studio_plugins PUBLIC ERGO_STUDIO_HAS_REGISTRY=1)
        if(EXISTS "${PROJECT_SOURCE_DIR}/trust/root.pem")
            ergo_embed_text(ergo_studio_plugins ergo_plugin_registry_root "${PROJECT_SOURCE_DIR}/trust/root.pem")
            target_compile_definitions(ergo_studio_plugins PRIVATE ERGO_STUDIO_HAS_REGISTRY_ROOT=1)
        endif()
        if(ERGO_BUILD_TESTS)
            add_executable(test_studio_registry tests/studio/test_registry.cpp)
            target_include_directories(test_studio_registry PRIVATE src/studio/registry)
            target_link_libraries(test_studio_registry PRIVATE ergo_studio_plugins ergo_studio_ingress ergo_gtest_main)
            find_program(ERGO_STUDIO_REGISTRY_NODE node)
            if(ERGO_STUDIO_REGISTRY_NODE)
                add_test(NAME studio_registry COMMAND "${ERGO_STUDIO_REGISTRY_NODE}"
                    "${PROJECT_SOURCE_DIR}/tests/studio/verify_plugin_registry.mjs" $<TARGET_FILE:test_studio_registry>)
                set_tests_properties(studio_registry PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
            else()
                add_test(NAME studio_registry COMMAND test_studio_registry)
            endif()
        endif()
    endif()
    # Remote play (spec/feature/tool/play.md) is Odeum's odeum_remote_play (Odeum
    # spec/feature/remote-play-library.md). ERGO_ODEUM_SOURCE_DIR = an Odeum checkout builds it here
    # (its dependencies come from Odeum's own CMake; pass FETCHCONTENT_SOURCE_DIR_* for an offline build).
    # Without it the play plugin still builds, runs and logs games, and refuses video and input.
    set(ERGO_ODEUM_SOURCE_DIR "" CACHE PATH "Odeum checkout for remote play in the play plugin (empty = no remote play)")
    if(ERGO_ODEUM_SOURCE_DIR)
        set(ODEUM_BUILD_RELAY OFF CACHE BOOL "" FORCE)
        set(ODEUM_BUILD_LESSON OFF CACHE BOOL "" FORCE)
        set(ODEUM_BUILD_RUNNER OFF CACHE BOOL "" FORCE)
        set(ODEUM_BUILD_REMOTE_PLAY ON CACHE BOOL "" FORCE)
        set(_ergo_build_testing ${BUILD_TESTING})
        set(BUILD_TESTING OFF)   # Odeum's own tests run in Odeum
        add_subdirectory(${ERGO_ODEUM_SOURCE_DIR}/native ${CMAKE_BINARY_DIR}/_odeum EXCLUDE_FROM_ALL)
        set(BUILD_TESTING ${_ergo_build_testing})
        target_sources(ergo_studio_plugins PRIVATE tools/studio/plugins/play/remote_play_odeum.cpp)
        target_link_libraries(ergo_studio_plugins PRIVATE Odeum::remote_play)
        message(STATUS "ergo_studio_plugins: remote play from Odeum (${ERGO_ODEUM_SOURCE_DIR})")
    else()
        target_sources(ergo_studio_plugins PRIVATE tools/studio/plugins/play/remote_play_unavailable.cpp)
    endif()
    if(TARGET pictor AND TARGET Lorica::boundary)
        target_sources(ergo_studio_plugins PRIVATE
            tools/studio/plugins/asset_import/asset_catalog.cpp
            tools/studio/plugins/asset_import/asset_import_plugin.cpp
            tools/studio/plugins/asset_import/capture_request.cpp
            tools/studio/plugins/asset_import/import_assets.cpp
            tools/studio/plugins/asset_import/model_analysis.cpp
            tools/studio/plugins/asset_import/static_model_source.cpp
            tools/studio/plugins/asset_import/preview_mesh.cpp
            tools/studio/plugins/asset_import/source_family.cpp)
        target_link_libraries(ergo_studio_plugins PRIVATE pictor Lorica::boundary)
        target_compile_definitions(ergo_studio_plugins PUBLIC ERGO_STUDIO_HAS_ASSET_IMPORT=1)
    endif()
    # situation plugin: edits a game's situation set and talks to ergo_situation_link
    # (spec/feature/tool/situation.md). Needs the core (ERGO_BUILD_SITUATION).
    if(TARGET ergo_situation)
        target_sources(ergo_studio_plugins PRIVATE
            tools/studio/plugins/situation/live_games.cpp
            tools/studio/plugins/situation/situation_files.cpp
            tools/studio/plugins/situation/situation_json.cpp
            tools/studio/plugins/situation/situation_live_routes.cpp
            tools/studio/plugins/situation/situation_paths.cpp
            tools/studio/plugins/situation/situation_plugin.cpp
            tools/studio/plugins/situation/situation_store.cpp)
        target_link_libraries(ergo_studio_plugins PUBLIC ergo_situation)
        target_compile_definitions(ergo_studio_plugins PUBLIC ERGO_STUDIO_HAS_SITUATION=1)
    endif()
    ergo_hardening_mark_network(ergo_studio_plugins)
    if(MSVC)
        target_compile_options(ergo_studio_plugins PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_studio_plugins
            tests/studio/test_studio_plugins.cpp
            tests/studio/test_studio_files.cpp
            tests/studio/test_studio_thaleia.cpp
            tests/studio/test_studio_terpsichore.cpp
            tests/studio/test_studio_melpomene.cpp
            tests/studio/test_studio_ui_layout.cpp
            tests/studio/test_studio_render_pipeline.cpp
            tests/studio/test_studio_pose_camera.cpp
            tests/studio/test_studio_face_feature.cpp
            tests/studio/test_studio_glb_preview.cpp
            tests/studio/test_studio_formula_wireframe.cpp
            tests/studio/test_studio_vfx_suggest.cpp
            tests/studio/test_studio_vfx_breed.cpp
            tests/studio/test_studio_studio_domain.cpp
            tests/studio/test_studio_studio_api.cpp
            tests/studio/test_studio_log.cpp
            tests/studio/test_studio_scene_editor.cpp
            tests/studio/test_studio_game_ops.cpp
            tests/studio/test_studio_web.cpp
            tests/studio/test_studio_sfx_lab.cpp
            tests/studio/test_studio_bgm_lab.cpp
            tests/studio/test_studio_play.cpp
            tests/studio/test_studio_profile_source.cpp
            tests/studio/test_studio_tables.cpp
        )
        target_link_libraries(test_studio_plugins PRIVATE ergo_studio_plugins ergo_gtest_main)
        if(TARGET ergo_situation)
            # The tab's decisions (situation_view_model) need no window, so they are tested here.
            target_sources(test_studio_plugins PRIVATE
                tests/studio/test_studio_situation.cpp
                tests/studio/test_studio_situation_guard.cpp
                tests/studio/test_studio_situation_live.cpp
                tests/studio/test_studio_situation_model.cpp
                tools/studio/views/situation_view_model.cpp)
        endif()
        if(MSVC)
            target_compile_options(test_studio_plugins PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_plugins COMMAND test_studio_plugins)
        if(TARGET pictor AND TARGET Lorica::boundary)
            add_executable(test_studio_asset_import tests/studio/test_studio_asset_import.cpp)
            target_link_libraries(test_studio_asset_import PRIVATE ergo_studio_plugins ergo_studio_ingress
                ergo_gtest_main pictor)
            add_test(NAME test_studio_asset_import COMMAND test_studio_asset_import)
        endif()
    endif()

    # ergo_studio_views : native tabs drawn from each plugin's own HTTP API (no GPU)
    if(TARGET ergo_studio_ui)
        add_library(ergo_studio_views STATIC
            tools/studio/views/api_view.cpp
            tools/studio/views/asset_import_view.cpp
            tools/studio/views/assets_view.cpp
            tools/studio/views/explorer_view.cpp
            tools/studio/views/git_view.cpp
            tools/studio/views/services_view.cpp
            tools/studio/views/tuning_view.cpp
            tools/studio/views/json_render.cpp
            tools/studio/views/lesson_view.cpp
            tools/studio/views/log_view.cpp
            tools/studio/views/lookdev_view.cpp
            tools/studio/views/musa_views.cpp
            tools/studio/views/play_view.cpp
            tools/studio/views/plugin_api.cpp
            tools/studio/views/render_pipeline_view.cpp
            tools/studio/views/scene_editor_view.cpp
            tools/studio/views/studio_view.cpp
            tools/studio/views/tables_view.cpp
            tools/studio/views/thaleia_view.cpp
            tools/studio/views/vfx_suggest_view.cpp
            tools/studio/views/view_registry.cpp
        )
        target_include_directories(ergo_studio_views PUBLIC tools/studio)
        target_link_libraries(ergo_studio_views PUBLIC ergo_studio_ui ergo_studio_host ergo_studio_plugins)
        if(TARGET ergo_studio_registry)
            target_sources(ergo_studio_views PRIVATE tools/studio/views/studio_plugins_view.cpp)
        endif()
        if(TARGET ergo_situation)
            target_sources(ergo_studio_views PRIVATE
                tools/studio/views/situation_view.cpp
                tools/studio/views/situation_view_live.cpp
                tools/studio/views/situation_view_model.cpp)
        endif()
        if(MSVC)
            target_compile_options(ergo_studio_views PRIVATE /utf-8)
        endif()
        if(ERGO_BUILD_TESTS)
            add_executable(test_studio_views tests/studio/test_studio_views.cpp)
            target_link_libraries(test_studio_views PRIVATE ergo_studio_views ergo_studio_plugins ergo_gtest_main)
            if(MSVC)
                target_compile_options(test_studio_views PRIVATE /utf-8)
            endif()
            add_test(NAME test_studio_views COMMAND test_studio_views)
            # The Tela declaration over the real views: document shape, tabs, two screens, /shell/ws.
            if(TARGET ergo_studio_tela)
                add_executable(test_studio_tela tests/studio/test_studio_tela.cpp
                    tests/studio/test_scene_preview_raster.cpp tools/studio/scene_preview_raster.cpp)
                target_include_directories(test_studio_tela PRIVATE tools/studio)
                target_link_libraries(test_studio_tela PRIVATE ergo_studio_tela ergo_studio_views ergo_studio_plugins ergo_gtest_main)
                if(MSVC)
                    target_compile_options(test_studio_tela PRIVATE /utf-8)
                endif()
                add_test(NAME test_studio_tela COMMAND test_studio_tela)
            endif()
        endif()
    endif()

    # "lesson" plugin (spec/feature/tool/lesson.md): link / protocol / checks / session, the bridge to the
    # variable plugin (composition root), and the tab when ergo_studio_views exists.
    if(ERGO_BUILD_TESTS)
        add_executable(test_studio_lesson
            tests/studio/test_studio_lesson.cpp
            tools/studio/lesson_variables.cpp
        )
        target_link_libraries(test_studio_lesson PRIVATE ergo_studio_plugins ergo_gtest_main)
        if(TARGET ergo_studio_views)
            target_sources(test_studio_lesson PRIVATE tests/studio/test_studio_lesson_view.cpp)
            target_link_libraries(test_studio_lesson PRIVATE ergo_studio_views)
        endif()
        if(MSVC)
            target_compile_options(test_studio_lesson PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_lesson COMMAND test_studio_lesson)

        # Upper bounds of the pasted link and odeum-lesson's replies (spec/setup/hardening.md "入力の上限").
        add_executable(test_studio_lesson_limits tests/studio/test_studio_lesson_limits.cpp)
        target_link_libraries(test_studio_lesson_limits PRIVATE ergo_studio_plugins ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_studio_lesson_limits PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_lesson_limits COMMAND test_studio_lesson_limits)

        # The presenter's demo switches against a real ergo_bind engine over the Studio's own loopback server.
        if(TARGET ergo_bind)
            add_executable(test_studio_lesson_game
                tests/studio/test_studio_lesson_game.cpp
                tools/studio/lesson_variables.cpp
            )
            target_link_libraries(test_studio_lesson_game PRIVATE
                ergo_studio_plugins ergo_studio_host ergo_studio_net ergo_bind ergo_gtest_main)
            if(MSVC)
                target_compile_options(test_studio_lesson_game PRIVATE /utf-8)
            endif()
            add_test(NAME test_studio_lesson_game COMMAND test_studio_lesson_game)
        endif()
    endif()

    # "sonus" plugin (spec/feature/tool/sonus.md): only in builds with Sonus (cmake/ErgoSonus.cmake).
    #   ergo_studio_sonus_link : the one C++20 file (snd::tool::Session, Sonus::tool_core PRIVATE)
    #   ergo_studio_sonus      : plugin / routes / JSON (C++17; cxx_std_20 does not travel past the link target)
    #   ergo_studio_sonus_view : the tab (ui_kit, C++17)
    if(_ergo_studio_sonus)
        add_library(ergo_studio_sonus_link STATIC
            tools/studio/plugins/sonus/sonus_link.cpp
            tools/studio/plugins/sonus/sonus_shown.cpp
        )
        target_include_directories(ergo_studio_sonus_link PUBLIC tools/studio)
        target_link_libraries(ergo_studio_sonus_link PRIVATE Sonus::tool_core)
        add_library(ergo_studio_sonus STATIC
            tools/studio/plugins/sonus/recording_path.cpp
            tools/studio/plugins/sonus/sonus_plugin.cpp
            tools/studio/plugins/sonus/sonus_routes.cpp
            tools/studio/plugins/sonus/sonus_shown_json.cpp
        )
        target_link_libraries(ergo_studio_sonus PUBLIC ergo_studio_plugins ergo_studio_sonus_link)
        set(_ergo_studio_sonus_targets ergo_studio_sonus_link ergo_studio_sonus)
        if(TARGET ergo_studio_ui)
            add_library(ergo_studio_sonus_view STATIC tools/studio/views/sonus_view.cpp)
            target_link_libraries(ergo_studio_sonus_view PUBLIC ergo_studio_sonus ergo_studio_ui)
            list(APPEND _ergo_studio_sonus_targets ergo_studio_sonus_view)
        endif()
        foreach(_t IN LISTS _ergo_studio_sonus_targets)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(${_t} PRIVATE -Wall -Wextra)
            endif()
        endforeach()

        if(ERGO_BUILD_TESTS AND NOT ERGO_SONUS_LIVELINK)
            message(WARNING "ergo: test_studio_sonus is not registered: the Sonus game needs its live link (SND_LIVELINK=ON)")
        elseif(ERGO_BUILD_TESTS)
            # A Sonus game in the same process (C API, silent device, live link on a loopback
            # port) and the plugin connected to it. The test itself builds the game's bank with
            # the tool's project model, so it is C++20 (Sonus::tool_core).
            add_executable(test_studio_sonus
                tests/studio/test_studio_sonus.cpp
                tests/studio/sonus_test_game.cpp
            )
            target_link_libraries(test_studio_sonus PRIVATE ergo_studio_sonus Sonus::sonus Sonus::tool_core ergo_gtest_main)
            if(TARGET ergo_studio_sonus_view)
                target_sources(test_studio_sonus PRIVATE tests/studio/test_studio_sonus_view.cpp)
                target_link_libraries(test_studio_sonus PRIVATE ergo_studio_sonus_view)
            endif()
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
                target_compile_options(test_studio_sonus PRIVATE -Wall -Wextra)
            endif()
            add_test(NAME test_studio_sonus COMMAND test_studio_sonus)
            set_tests_properties(test_studio_sonus PROPERTIES TIMEOUT 600)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_shuriken_migrator — Unity ParticleSystem (Shuriken) → ergo_particle
#   * 依存ゼロの最小 YAML スキャナで .prefab/.unity から !u!198 ブロックを抽出
#   * MinMaxCurve / 主要 Module を ParticleEffectConfig へ写像
#   * CLI 実行ファイル shuriken_migrator も同時 build
# ---------------------------------------------------------------------------
if(ERGO_BUILD_SHURIKEN_MIGRATOR AND ERGO_BUILD_PARTICLE AND ERGO_BUILD_GPU_PARTICLE)
    add_library(ergo_shuriken_migrator STATIC
        src/shuriken_migrator/migrator.cpp
        src/shuriken_migrator/gpu_target.cpp
    )
    target_include_directories(ergo_shuriken_migrator PUBLIC include)
    target_link_libraries(ergo_shuriken_migrator PUBLIC ergo_particle ergo_gpu_particle)
    if(MSVC)
        target_compile_options(ergo_shuriken_migrator PUBLIC /utf-8)
    endif()

    add_executable(shuriken_migrator tools/shuriken_migrator/main.cpp)
    target_link_libraries(shuriken_migrator PRIVATE ergo_shuriken_migrator)
    if(MSVC)
        target_compile_options(shuriken_migrator PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_shuriken_migrator tests/shuriken_migrator/test_shuriken_migrator.cpp)
        target_link_libraries(test_shuriken_migrator PRIVATE ergo_shuriken_migrator ergo_gtest_main)
        add_test(NAME test_shuriken_migrator COMMAND test_shuriken_migrator)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_render — Pictor の上・ゲームの下に入る横断オーケストレーション層。
#   * RenderContext  — Pictor ハンドル束
#   * IRenderLayer   — サブレンダラ統一インターフェース
#   * FrameContext   — 毎フレーム可変データ + カメラ math (look_at / perspective)
#   * FrameComposer  — パス構成 + フレームループ (acquire→update→record→submit→present)
#   * ScreenshotBridge — HTTP↔レンダースレッドのスクリーンショット同期
#   * asset_paths    — シェーダ/アセットルートの上方探索ユーティリティ
#   * StageRenderer  — 色キューブ描画の共通レイヤー (PrivateGame から移植)
#   * RenderBackend  — 実描画バックエンドのビルド時契約 (desktop/Android/iOS)
#   * RenderRequirements — RenderContext が実描画の前提を満たすかの型付き検査
#
# Vulkan 非依存部分 (カメラ math / asset path / ScreenshotBridge /
# FrameComposer のパス列管理) は常にビルドする。 Vulkan 依存の実描画経路は
# `pictor` ターゲットが公開する runtime Vulkan contract (PICTOR_HAS_VULKAN) を
# 正本に、 desktop / Android / iOS それぞれの出所で有効化する
# (判定は cmake/ErgoRenderBackend.cmake)。 実描画を確保できない構成は
# STATUS で黙って通さず、 警告または構成エラーにする。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_RENDER)
    add_library(ergo_render STATIC
        src/render/frame_context.cpp
        src/render/frame_composer.cpp
        src/render/screenshot_bridge.cpp
        src/render/asset_paths.cpp
        src/render/stage_renderer.cpp
        src/render/render_backend.cpp
        src/render/render_requirements.cpp
    )
    target_include_directories(ergo_render PUBLIC include)
    target_link_libraries(ergo_render PUBLIC Threads::Threads)
    target_link_libraries(ergo_render PRIVATE ergo_common)  # asset_paths: env_var (環境変数の上書き)
    # MSVC は BOM なし UTF-8 を CodePage 932 として読むので /utf-8 を渡す。
    if(MSVC)
        target_compile_options(ergo_render PUBLIC /utf-8)
    endif()

    # 実描画経路 (FrameComposer の run_frame、 StageRenderer の pipeline 構築)
    # の可否は ErgoRenderBackend.cmake がプラットフォーム中立に判定する。
    # デスクトップは Vulkan SDK、 Android は NDK 同梱 Vulkan、 iOS は MoltenVK
    # で、 いずれも pictor が公開する PICTOR_HAS_VULKAN が正本。
    # `Vulkan::Vulkan` の不在だけでモバイルの描画を無効化しない (KD-MOB-001)。
    include(ErgoRenderBackend)
    ergo_render_resolve_backend(ERGO_RENDER_BACKEND)
    ergo_render_enforce_backend(ERGO_RENDER_BACKEND)

    if(ERGO_RENDER_BACKEND_ENABLED)
        target_link_libraries(ergo_render PUBLIC pictor ${ERGO_RENDER_BACKEND_LIBRARIES})
        target_compile_definitions(ergo_render PUBLIC ${ERGO_RENDER_BACKEND_DEFINITIONS})
        # StageRenderer 用 SPIR-V を bake (glslc がある環境のみ)。
        # モバイルは bake 済み SPIR-V をホストのパッケージが配る前提なので、
        # glslc 不在は実描画可否の判定に影響しない。
        if(Vulkan_GLSLC_EXECUTABLE)
            set(_RENDER_SHADERS
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/stage.vert
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/stage.frag
            )
            set(_RENDER_SPIRV)
            foreach(SHADER ${_RENDER_SHADERS})
                get_filename_component(N ${SHADER} NAME)
                set(OUT ${CMAKE_BINARY_DIR}/shaders/${N}.spv)
                add_custom_command(
                    OUTPUT ${OUT}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/shaders
                    COMMAND ${Vulkan_GLSLC_EXECUTABLE} ${SHADER} -o ${OUT}
                    DEPENDS ${SHADER}
                    COMMENT "ergo_render: compiling ${N} -> SPIR-V")
                list(APPEND _RENDER_SPIRV ${OUT})
            endforeach()
            add_custom_target(ergo_render_shaders ALL DEPENDS ${_RENDER_SPIRV})
            add_dependencies(ergo_render ergo_render_shaders)
        endif()
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME
                test_frame_context test_asset_paths
                test_screenshot_bridge test_frame_composer
                test_render_backend)
            add_executable(${NAME} tests/render/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_render ergo_gtest_main)
            if(MSVC)
                target_compile_options(${NAME} PRIVATE /utf-8)
            endif()
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()

        # 出所名定義の作り方は実描画の有無に依存させずに検査する
        # (実描画が無効な構成ではこの定義の経路がビルドされないため)。
        add_executable(test_render_vulkan_source_define
            tests/render/test_render_vulkan_source_define.cpp)
        target_link_libraries(test_render_vulkan_source_define PRIVATE ergo_gtest_main)
        ergo_render_vulkan_source_definition(_test_source_definition "Vulkan SDK")
        target_compile_definitions(test_render_vulkan_source_define
            PRIVATE "${_test_source_definition}")
        if(MSVC)
            target_compile_options(test_render_vulkan_source_define PRIVATE /utf-8)
        endif()
        add_test(NAME test_render_vulkan_source_define
            COMMAND test_render_vulkan_source_define)
    endif()
endif()


# ---------------------------------------------------------------------------
# ergo_figure — 見た目 (塗りの式と値) ごと書き出したモデル (.ergofig) を読んで描く。
#   * ergo_figure        — 読み込み・動き・値の組み立て・ファイルの見張り・式の
#                          組み立て (glslc を呼ぶ)。 Vulkan に依存しない
#   * ergo_figure_render — 描く側と、 ergo_render に重ねるレイヤー。 実描画の
#                          経路があるときだけ
# ---------------------------------------------------------------------------
if(ERGO_BUILD_FIGURE AND NOT TARGET ergo_io)
    message(STATUS "ergo_figure: not built (needs ergo_io)")
elseif(ERGO_BUILD_FIGURE)
    add_library(ergo_figure STATIC
        src/figure/figure_math.cpp
        src/figure/figure_file.cpp
        src/figure/figure_pose.cpp
        src/figure/figure_frame.cpp
        src/figure/figure_controls.cpp
        src/figure/figure_watch.cpp
        src/figure/figure_process.cpp
        src/figure/figure_shaders.cpp)
    target_include_directories(ergo_figure PUBLIC include)
    target_link_libraries(ergo_figure PUBLIC Threads::Threads PRIVATE ergo_common ergo_io)
    if(MSVC)
        target_compile_options(ergo_figure PUBLIC /utf-8)
    endif()

    if(TARGET ergo_render AND TARGET pictor AND ERGO_RENDER_BACKEND_ENABLED)
        add_library(ergo_figure_render STATIC
            src/figure/figure_gpu.cpp
            src/figure/figure_renderer.cpp
            src/figure/figure_layer.cpp)
        target_link_libraries(ergo_figure_render PUBLIC ergo_figure ergo_render pictor)
    else()
        message(STATUS "ergo_figure: real render path absent — ergo_figure_render skipped")
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_figure_file test_figure_pose test_figure_frame test_figure_controls test_figure_watch test_figure_shaders)
            add_executable(${NAME} tests/figure/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_figure ergo_io ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()


# ---------------------------------------------------------------------------
# ergo_tela_graph — Ergo の可視化の共通出口。 配置済みの関係図を Tela へ渡す。
#   * ergo_tela_graph      — 関係図の値型 + TELA_GRAPH 1 の検査・書き出し。
#                            Tela に依存しない (常時ビルド・テスト可)。
#   * ergo_tela_graph_tela — 関係図 → tela::Graph (プロセス内描画)。
#                            `Tela::Graph` ターゲットがあるときだけ (C++20)。
# 表示は Tela の tela_view / tela_overlay (--graph <file>)。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_TELA_GRAPH)
    add_library(ergo_tela_graph STATIC src/tela_graph/writer.cpp)
    target_include_directories(ergo_tela_graph PUBLIC include)
    if(MSVC)
        target_compile_options(ergo_tela_graph PUBLIC /utf-8)
    endif()

    if(NOT TARGET Tela::Graph)
        find_package(Tela CONFIG QUIET)
    endif()
    if(TARGET Tela::Graph)
        add_library(ergo_tela_graph_tela STATIC src/tela_graph/tela_adapter.cpp)
        target_link_libraries(ergo_tela_graph_tela PUBLIC ergo_tela_graph Tela::Graph)
        target_compile_features(ergo_tela_graph_tela PUBLIC cxx_std_20)
        target_compile_definitions(ergo_tela_graph_tela PUBLIC ERGO_TELA_GRAPH_HAS_TELA=1)
        message(STATUS "ergo_tela_graph: Tela adapter enabled")
    else()
        message(STATUS "ergo_tela_graph: Tela::Graph absent — in-process Tela adapter skipped")
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_tela_graph_writer tests/tela_graph/test_tela_graph_writer.cpp)
        target_link_libraries(test_tela_graph_writer PRIVATE ergo_tela_graph ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_tela_graph_writer PRIVATE /utf-8)
        endif()
        add_test(NAME test_tela_graph_writer COMMAND test_tela_graph_writer)
        if(TARGET ergo_tela_graph_tela)
            add_executable(test_tela_graph_adapter tests/tela_graph/test_tela_graph_adapter.cpp)
            target_link_libraries(test_tela_graph_adapter PRIVATE ergo_tela_graph_tela ergo_gtest_main)
            if(MSVC)
                target_compile_options(test_tela_graph_adapter PRIVATE /utf-8)
            endif()
            add_test(NAME test_tela_graph_adapter COMMAND test_tela_graph_adapter)
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_render_viz — Pictor の描画パイプラインを関係図にする (出口は ergo_tela_graph)。
#   * ergo_render_viz        — スナップショット + 配置。 Pictor に依存しない。
#   * ergo_render_viz_pictor — PipelineProfileDef / FrameStats → スナップショット。
#                              `pictor` ターゲットがあるときだけ。
#   * ergo_render_viz (CLI)  — プロファイル JSON / プリセット → .tela ファイル。
#                              pictor があるときだけ。
# ergo_render とは独立 (モジュール間の cross-import をしない)。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_RENDER_VIZ AND TARGET ergo_tela_graph)
    add_library(ergo_render_viz STATIC
        src/render_viz/pipeline_labels.cpp
        src/render_viz/pipeline_layout.cpp
    )
    target_include_directories(ergo_render_viz PUBLIC include)
    target_link_libraries(ergo_render_viz PUBLIC ergo_tela_graph)
    if(MSVC)
        target_compile_options(ergo_render_viz PUBLIC /utf-8)
    endif()

    if(TARGET pictor)
        add_library(ergo_render_viz_pictor STATIC src/render_viz/pictor_snapshot.cpp)
        target_link_libraries(ergo_render_viz_pictor PUBLIC ergo_render_viz pictor)
        target_compile_features(ergo_render_viz_pictor PUBLIC cxx_std_20)
        target_compile_definitions(ergo_render_viz_pictor PUBLIC ERGO_RENDER_VIZ_HAS_PICTOR=1)

        add_executable(ergo_render_viz_cli tools/render_viz/main.cpp)
        # PDB_NAME: 同名ライブラリの ergo_render_viz.pdb と MSVC のリンカ PDB を取り合わない (LNK1201)
        set_target_properties(ergo_render_viz_cli PROPERTIES OUTPUT_NAME ergo_render_viz PDB_NAME ergo_render_viz_cli)
        target_link_libraries(ergo_render_viz_cli PRIVATE ergo_render_viz_pictor)
        message(STATUS "ergo_render_viz: Pictor adapter + CLI enabled")
    else()
        message(STATUS "ergo_render_viz: pictor target absent — Pictor adapter / CLI skipped")
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_render_viz_layout tests/render_viz/test_render_viz_layout.cpp)
        target_link_libraries(test_render_viz_layout PRIVATE ergo_render_viz ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_render_viz_layout PRIVATE /utf-8)
        endif()
        add_test(NAME test_render_viz_layout COMMAND test_render_viz_layout)
    endif()
elseif(ERGO_BUILD_RENDER_VIZ)
    message(STATUS "ergo_render_viz: requires ERGO_BUILD_TELA_GRAPH — skipped")
endif()

# ---------------------------------------------------------------------------
# Package hub visualisation (spec/feature/package-hub.md §5, stage S3).
#   * ergo_graph_layout  — 抽象グラフ → 配置済み tela_graph::Graph (層別配置)。
#   * ergo_package_model — resolved.json / File API codemodel v2 → PackageModel。
#   * ergo_package_scan  — observe の兄弟チェックアウト → 根拠付きの使用関係 (UsageModel)。
#   * ergo_package_viz   — PackageModel → P1 packages / P2 targets、 UsageModel → P3 usage
#                          (簡約・畳み・分割)。
#   * ergo_package_viz (CLI、 ターゲット ergo_package_viz_cli) と
#     ergo_package_graphs (build/graphs/ に図を書くカスタムターゲット)。
# 依存は package_viz → package_model / package_scan / graph_layout → tela_graph の一方向
# (package_scan と package_model は互いに import しない)。
# Pictor / Tela に依存せず常時ビルド・テスト可。 ergo_render_viz とは互いに import しない。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_GRAPH_LAYOUT AND TARGET ergo_tela_graph)
    add_library(ergo_graph_layout STATIC
        src/graph_layout/layering.cpp
        src/graph_layout/ordering.cpp
        src/graph_layout/routing.cpp
        src/graph_layout/layered_layout.cpp
    )
    target_include_directories(ergo_graph_layout PUBLIC include)
    target_link_libraries(ergo_graph_layout PUBLIC ergo_tela_graph)
    if(MSVC)
        target_compile_options(ergo_graph_layout PUBLIC /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_graph_layout tests/graph_layout/test_graph_layout.cpp)
        target_link_libraries(test_graph_layout PRIVATE ergo_graph_layout ergo_gtest_main)
        add_test(NAME test_graph_layout COMMAND test_graph_layout)
    endif()
elseif(ERGO_BUILD_GRAPH_LAYOUT)
    message(STATUS "ergo_graph_layout: requires ERGO_BUILD_TELA_GRAPH — skipped")
endif()

if(ERGO_BUILD_PACKAGE_MODEL)
    add_library(ergo_package_model STATIC
        src/package_model/json_access.cpp
        src/package_model/package_model.cpp
        src/package_model/resolved_reader.cpp
        src/package_model/file_api_reader.cpp
        src/package_model/layers.cpp
        src/package_model/attribution.cpp
        src/package_model/declaration_check.cpp
        src/package_model/version_label.cpp
        src/package_model/loader.cpp
        src/package_model/watch_report_reader.cpp
        src/package_model/host_status_reader.cpp
        src/package_model/host_state_loader.cpp
    )
    target_include_directories(ergo_package_model PUBLIC include)
    target_link_libraries(ergo_package_model PUBLIC ergo_common)
    if(MSVC)
        target_compile_options(ergo_package_model PUBLIC /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_package_model tests/package_model/test_package_model.cpp
            tests/package_model/test_host_state.cpp)
        target_link_libraries(test_package_model PRIVATE ergo_package_model ergo_gtest_main)
        target_compile_definitions(test_package_model PRIVATE
            ERGO_PACKAGE_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_model/fixtures")
        add_test(NAME test_package_model COMMAND test_package_model)
    endif()
endif()

if(ERGO_BUILD_PACKAGE_SCAN)
    add_library(ergo_package_scan STATIC
        src/package_scan/usage_model.cpp
        src/package_scan/json_lines.cpp
        src/package_scan/gitmodules_reader.cpp
        src/package_scan/git_index_reader.cpp
        src/package_scan/package_json_reader.cpp
        src/package_scan/manifest_reader.cpp
        src/package_scan/scope.cpp
        src/package_scan/source.cpp
        src/package_scan/resolver.cpp
        src/package_scan/scan.cpp
    )
    target_include_directories(ergo_package_scan PUBLIC include)
    target_link_libraries(ergo_package_scan PUBLIC ergo_common)
    if(MSVC)
        target_compile_options(ergo_package_scan PUBLIC /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_package_scan tests/package_scan/test_package_scan.cpp)
        target_link_libraries(test_package_scan PRIVATE ergo_package_scan ergo_gtest_main)
        target_compile_definitions(test_package_scan PRIVATE
            ERGO_PACKAGE_SCAN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_scan/fixtures")
        add_test(NAME test_package_scan COMMAND test_package_scan)
    endif()
endif()

if(ERGO_BUILD_PACKAGE_VIZ AND TARGET ergo_package_model AND TARGET ergo_package_scan
   AND TARGET ergo_graph_layout)
    add_library(ergo_package_viz STATIC
        src/package_viz/groups.cpp
        src/package_viz/labels.cpp
        src/package_viz/package_view.cpp
        src/package_viz/target_view.cpp
        src/package_viz/reduction.cpp
        src/package_viz/collapse_focus.cpp
        src/package_viz/split.cpp
        src/package_viz/fit.cpp
        src/package_viz/usage_view.cpp
        src/package_viz/host_labels.cpp
        src/package_viz/host_view.cpp
    )
    target_include_directories(ergo_package_viz PUBLIC include)
    target_link_libraries(ergo_package_viz PUBLIC ergo_package_model ergo_package_scan ergo_graph_layout)

    add_executable(ergo_package_viz_cli
        tools/package_viz/main.cpp
        tools/package_viz/cli_options.cpp
        tools/package_viz/version_probe.cpp
        tools/package_viz/usage_command.cpp
        tools/package_viz/host_command.cpp
    )
    # PDB_NAME: 同名ライブラリの ergo_package_viz.pdb と MSVC のリンカ PDB を取り合わない (LNK1201)
    set_target_properties(ergo_package_viz_cli PROPERTIES OUTPUT_NAME ergo_package_viz PDB_NAME ergo_package_viz_cli)
    target_link_libraries(ergo_package_viz_cli PRIVATE ergo_package_viz)

    # cmake --build <build> --target ergo_package_graphs → <build>/graphs/{packages,targets,usage,host}.tela
    # (P1 / P2 はトップの構成の resolved.json と File API の返答、 P3 はマニフェストの observe が指す
    # ERGO_PACKAGES_SIBLING_ROOT の兄弟チェックアウト。 未設定なら観測対象は未観測として描く。
    # P4 はトップのソース (ホスト) の .ergo/watch-report.json と <build>/ergo-packages.status.json
    # (ergo_pkg watch / ergo_pkg status が書く。 無ければ札は "—")。
    # P2 は File API の返答が要る (CMake 3.27+ は 1 回の構成で、 それ未満は 2 回目の構成で返る) ので最後に
    # 書く: 返答が無くて止まっても P1 / P3 / P4 は書けている。
    set(_ergo_graphs_dir "${CMAKE_BINARY_DIR}/graphs")
    set(_ergo_usage_root "")
    if(ERGO_PACKAGES_SIBLING_ROOT)
        set(_ergo_usage_root --root "${ERGO_PACKAGES_SIBLING_ROOT}")
    endif()
    add_custom_target(ergo_package_graphs
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_ergo_graphs_dir}"
        COMMAND ergo_package_viz_cli "${CMAKE_BINARY_DIR}" --view packages
                --out "${_ergo_graphs_dir}/packages.tela"
        COMMAND ergo_package_viz_cli "${CMAKE_BINARY_DIR}" --view usage ${_ergo_usage_root}
                --manifest "${CMAKE_CURRENT_SOURCE_DIR}/ergo-packages.json"
                --out "${_ergo_graphs_dir}/usage.tela"
        COMMAND ergo_package_viz_cli "${CMAKE_BINARY_DIR}" --view host --host "${CMAKE_SOURCE_DIR}"
                --out "${_ergo_graphs_dir}/host.tela"
        COMMAND ergo_package_viz_cli "${CMAKE_BINARY_DIR}" --view targets
                --out "${_ergo_graphs_dir}/targets.tela"
        DEPENDS ergo_package_viz_cli
        COMMENT "ergo_package_viz: writing package graphs to ${_ergo_graphs_dir}"
        VERBATIM)
    unset(_ergo_graphs_dir)
    unset(_ergo_usage_root)

    if(ERGO_BUILD_TESTS)
        add_executable(test_package_viz tests/package_viz/test_package_viz.cpp
            tests/package_viz/test_usage_view.cpp
            tests/package_viz/test_host_view.cpp)
        target_link_libraries(test_package_viz PRIVATE ergo_package_viz ergo_gtest_main)
        target_compile_definitions(test_package_viz PRIVATE
            ERGO_PACKAGE_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_model/fixtures"
            ERGO_PACKAGE_SCAN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_scan/fixtures")
        add_test(NAME test_package_viz COMMAND test_package_viz)
        if(TARGET ergo_tela_graph_tela)
            # Tela がある構成だけ: 書いた図を Tela 本体の load_graph が受理すること。
            add_executable(test_package_viz_tela tests/package_viz/test_package_viz_tela.cpp)
            target_link_libraries(test_package_viz_tela PRIVATE
                ergo_package_viz ergo_tela_graph_tela ergo_gtest_main)
            target_compile_definitions(test_package_viz_tela PRIVATE
                ERGO_PACKAGE_MODEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_model/fixtures")
            add_test(NAME test_package_viz_tela COMMAND test_package_viz_tela)
        endif()
    endif()
elseif(ERGO_BUILD_PACKAGE_VIZ)
    message(STATUS "ergo_package_viz: requires ergo_package_model, ergo_package_scan and ergo_graph_layout — skipped")
endif()

# ---------------------------------------------------------------------------
# Package manager (spec/feature/package-manager.md §2, stages W1 / W2).
#   * ergo_package_manager — ホストの宣言 (ergo-packages.json の host 節) の読み取りと検査、
#     漏れ検査 (§8)、 ブートストラップの生成と古さの判定、 init の計画、 一覧。
#     W2: 書式を保つ書き換え (add / remove / pin)、 持ち主の判定、 版の解決 (IRevResolver)。
#   * ergo_pkg (CLI、 ターゲット ergo_pkg_cli) — init / list / doctor / fetch、 W2 の add / remove / update (W3 の outdated / watch は下の package watch)。
# 依存は tools/package_cli → package_manager → ergo_common の一方向。 Pictor / Tela に依存せず
# 常時ビルド・テスト可。 git / cmake の起動は CLI 側だけ (ライブラリはプロセスを起こさない)。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_PACKAGE_MANAGER)
    add_library(ergo_package_manager STATIC
        src/package_manager/finding.cpp
        src/package_manager/json_fields.cpp
        src/package_manager/manifest_packages.cpp
        src/package_manager/ergo_manifest.cpp
        src/package_manager/host_declaration.cpp
        src/package_manager/declaration_check.cpp
        src/package_manager/leak_check.cpp
        src/package_manager/bootstrap.cpp
        src/package_manager/init_plan.cpp
        src/package_manager/upm_declaration.cpp
        src/package_manager/package_list.cpp
        src/package_manager/json_scan.cpp
        src/package_manager/json_edit.cpp
        src/package_manager/package_owner.cpp
        src/package_manager/rev_resolution.cpp
        src/package_manager/declaration_edit.cpp
        src/package_manager/declaration_add.cpp
        src/package_manager/declaration_remove.cpp
        src/package_manager/test_results.cpp
        src/package_manager/host_status.cpp
    )
    target_include_directories(ergo_package_manager PUBLIC include)
    target_link_libraries(ergo_package_manager PUBLIC ergo_common)
    if(MSVC)
        target_compile_options(ergo_package_manager PUBLIC /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_package_manager
            tests/package_manager/test_declaration.cpp
            tests/package_manager/test_leak_check.cpp
            tests/package_manager/test_bootstrap_init.cpp
            tests/package_manager/test_package_list.cpp
            tests/package_manager/test_json_edit.cpp
            tests/package_manager/test_declaration_edit.cpp
            tests/package_manager/test_rev_resolution.cpp
            tests/package_manager/test_host_status.cpp)
        target_link_libraries(test_package_manager PRIVATE ergo_package_manager ergo_gtest_main)
        target_compile_definitions(test_package_manager PRIVATE
            ERGO_PACKAGE_MANAGER_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_manager/fixtures"
            ERGO_PACKAGE_MANAGER_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME test_package_manager COMMAND test_package_manager)
    endif()
endif()

# ---------------------------------------------------------------------------
# Package watch (spec/feature/package-manager.md §2.3 / §3, stage W3).
#   * ergo_package_watch — 依存の列挙、 IRefSource / IHistorySource (取得元の interface)、
#     観測・判定 (tag / track / off-main)、 前回状態と重複の抑止、 報告と出来事の書き手 (漏れ検査つき)。
#   * W4: IReviewSource / IRunSource (Revisor の local PR と Concordia の委託 run)、 run / review / merged と
#     由来 (pf / ai / human / unknown)、 loopback の URL の検査。
#   * W7: UPM ホスト (Unity プロジェクトの Packages/manifest.json の git 依存) の列挙。
# 向きは ergo_package_watch → ergo_package_manager → ergo_common。 git プロセスと HTTP は CLI のアダプタ
# (tools/package_cli/git_*_source.cpp、 revisor_review_source.cpp / concordia_run_source.cpp) にだけあり、
# ライブラリはプロセスを起こさずネットワークにも出ない。
# ---------------------------------------------------------------------------
if(ERGO_BUILD_PACKAGE_WATCH AND TARGET ergo_package_manager)
    add_library(ergo_package_watch STATIC
        src/package_watch/watch_dependency.cpp
        src/package_watch/ref_listing.cpp
        src/package_watch/semver.cpp
        src/package_watch/observation.cpp
        src/package_watch/detect.cpp
        src/package_watch/time_text.cpp
        src/package_watch/watch_state.cpp
        src/package_watch/watch_diff.cpp
        src/package_watch/watch_report.cpp
        src/package_watch/loopback_url.cpp
        src/package_watch/provenance_json.cpp
        src/package_watch/provenance.cpp
        src/package_watch/upm_dependency.cpp
    )
    target_include_directories(ergo_package_watch PUBLIC include)
    target_link_libraries(ergo_package_watch PUBLIC ergo_package_manager)
    if(ERGO_BUILD_TESTS)
        add_executable(test_package_watch
            tests/package_watch/test_detect.cpp
            tests/package_watch/test_diff.cpp
            tests/package_watch/test_report.cpp
            tests/package_watch/test_provenance.cpp
            tests/package_watch/test_upm.cpp)
        target_link_libraries(test_package_watch PRIVATE ergo_package_watch ergo_gtest_main)
        target_compile_definitions(test_package_watch PRIVATE
            ERGO_PACKAGE_WATCH_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/package_watch/fixtures")
        add_test(NAME test_package_watch COMMAND test_package_watch)
    endif()
elseif(ERGO_BUILD_PACKAGE_WATCH)
    message(STATUS "ergo_package_watch: requires ERGO_BUILD_PACKAGE_MANAGER — skipped")
endif()

if(ERGO_BUILD_TESTS)
    # W7: Unity パッケージ (unity/com.ludiars.ergo.packages) の構造と Fixtures のバイト一致。 Unity も dotnet も要らない。
    add_test(NAME test_unity_package_structure
        COMMAND ${CMAKE_COMMAND}
            -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_unity_package.cmake)
endif()

if(ERGO_BUILD_TESTS AND ERGO_BUILD_PACKAGE_MANAGER)
    # track キー (W3) は構成時の読み手の出力を変えない。
    add_test(NAME test_packages_track_key
        COMMAND ${CMAKE_COMMAND}
            -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/track_key
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_track_key.cmake)
endif()

if(ERGO_BUILD_PACKAGE_CLI AND TARGET ergo_package_manager)
    add_executable(ergo_pkg_cli
        tools/package_cli/main.cpp
        tools/package_cli/cli_args.cpp
        tools/package_cli/file_io.cpp
        tools/package_cli/process.cpp
        tools/package_cli/windows_command_line.cpp
        tools/package_cli/host_context.cpp
        tools/package_cli/upm_host.cpp
        tools/package_cli/cmd_init.cpp
        tools/package_cli/cmd_list.cpp
        tools/package_cli/cmd_doctor.cpp
        tools/package_cli/cmd_fetch.cpp
        tools/package_cli/git_rev_resolver.cpp
        tools/package_cli/edit_support.cpp
        tools/package_cli/cmd_add.cpp
        tools/package_cli/cmd_remove.cpp
        tools/package_cli/cmd_update.cpp
        tools/package_cli/status_inputs.cpp
        tools/package_cli/cmd_status.cpp
    )
    # 子プロセスはシェルを通さず argv のまま起動する (Windows: CreateProcessW、 POSIX: posix_spawnp)。
    if(WIN32)
        set(ERGO_PKG_CLI_LAUNCH_SOURCE tools/package_cli/process_launch_win.cpp)
    else()
        set(ERGO_PKG_CLI_LAUNCH_SOURCE tools/package_cli/process_launch_posix.cpp)
    endif()
    target_sources(ergo_pkg_cli PRIVATE ${ERGO_PKG_CLI_LAUNCH_SOURCE})
    set_target_properties(ergo_pkg_cli PROPERTIES OUTPUT_NAME ergo_pkg)
    target_link_libraries(ergo_pkg_cli PRIVATE ergo_package_manager)
    # 既定の Ergo / cmake はこのビルドのもの (--ergo / --cmake で上書き)。 バイナリにだけ入り、 リポには書かない。
    target_compile_definitions(ergo_pkg_cli PRIVATE
        ERGO_PKG_CLI_DEFAULT_ERGO_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        ERGO_PKG_CLI_DEFAULT_CMAKE="${CMAKE_COMMAND}")
    if(ERGO_BUILD_TESTS)
        # 引数がシェル解釈されずに 1 個ずつ届くこと・終了コード・出力のつなぎ方 (process.cpp)。
        add_executable(test_package_cli_echo_args tests/packages/package_cli_echo_args.cpp)
        add_executable(test_package_cli_process
            tests/packages/test_package_cli_process.cpp
            tools/package_cli/process.cpp
            tools/package_cli/windows_command_line.cpp
            ${ERGO_PKG_CLI_LAUNCH_SOURCE})
        target_include_directories(test_package_cli_process PRIVATE tools/package_cli)
        add_dependencies(test_package_cli_process test_package_cli_echo_args)
        if(MSVC)
            target_compile_options(test_package_cli_process PRIVATE /utf-8)
            target_compile_options(test_package_cli_echo_args PRIVATE /utf-8)
        endif()
        add_test(NAME test_package_cli_process
            COMMAND test_package_cli_process $<TARGET_FILE:test_package_cli_echo_args>)
        find_package(Git QUIET)
        if(GIT_EXECUTABLE)
            add_test(NAME test_package_cli
                COMMAND ${CMAKE_COMMAND}
                    -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                    -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/package_cli
                    -DERGO_PKG_CLI=$<TARGET_FILE:ergo_pkg_cli>
                    -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_package_cli.cmake)
            add_test(NAME test_package_cli_edit
                COMMAND ${CMAKE_COMMAND}
                    -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                    -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/package_cli_edit
                    -DERGO_PKG_CLI=$<TARGET_FILE:ergo_pkg_cli>
                    -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_package_cli_edit.cmake)
        endif()
        if(TARGET ergo_package_viz_cli)
            # W6: ergo_pkg status → ergo_package_viz --view host (JUnit 見本・欠けた入力・決定性)。
            add_test(NAME test_package_host_view
                COMMAND ${CMAKE_COMMAND}
                    -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                    -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/package_host_view
                    -DERGO_PKG_CLI=$<TARGET_FILE:ergo_pkg_cli>
                    -DERGO_PACKAGE_VIZ_CLI=$<TARGET_FILE:ergo_package_viz_cli>
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_package_host_view.cmake)
        endif()
    endif()
    # W3: outdated / watch (ergo_package_watch があるときだけ)。
    if(TARGET ergo_package_watch)
        if(ERGO_BUILD_TESTS)
            add_executable(test_package_cli_git_remote_source
                tests/packages/test_git_remote_source.cpp
                tools/package_cli/git_remote_source.cpp
                tools/package_cli/git_history.cpp
                tools/package_cli/file_io.cpp)
            target_include_directories(test_package_cli_git_remote_source PRIVATE tools/package_cli)
            target_link_libraries(test_package_cli_git_remote_source PRIVATE ergo_package_watch ergo_package_manager)
            add_test(NAME test_package_cli_git_remote_source COMMAND test_package_cli_git_remote_source)
        endif()
        target_sources(ergo_pkg_cli PRIVATE
            tools/package_cli/git_history.cpp
            tools/package_cli/git_remote_source.cpp
            tools/package_cli/git_sibling_source.cpp
            tools/package_cli/ref_source_router.cpp
            tools/package_cli/watch_paths.cpp
            tools/package_cli/watch_host.cpp
            tools/package_cli/watch_observe.cpp
            tools/package_cli/cmd_outdated.cpp
            tools/package_cli/cmd_watch.cpp
            tools/package_cli/provenance_endpoints.cpp
            tools/package_cli/provenance_sources.cpp)
        target_link_libraries(ergo_pkg_cli PRIVATE ergo_package_watch)
        target_compile_definitions(ergo_pkg_cli PRIVATE ERGO_PKG_CLI_WITH_WATCH=1)
        # W4: Revisor / Concordia の読み手は ergo_http (ERGO_BUILD_HTTP=ON) があるときだけ。 無ければ
        # --revisor-url / --concordia-url を渡しても sources.* は "unavailable" になる。
        if(TARGET ergo_http)
            target_sources(ergo_pkg_cli PRIVATE
                tools/package_cli/http_json_get.cpp
                tools/package_cli/revisor_review_source.cpp
                tools/package_cli/concordia_run_source.cpp)
            target_link_libraries(ergo_pkg_cli PRIVATE ergo_http)
            target_compile_definitions(ergo_pkg_cli PRIVATE ERGO_PKG_CLI_WITH_HTTP=1)
        endif()
        if(ERGO_BUILD_TESTS AND GIT_EXECUTABLE)
            add_test(NAME test_package_watch_cli
                COMMAND ${CMAKE_COMMAND}
                    -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                    -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/package_watch_cli
                    -DERGO_PKG_CLI=$<TARGET_FILE:ergo_pkg_cli>
                    -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_package_watch_cli.cmake)
        endif()
    endif()
elseif(ERGO_BUILD_PACKAGE_CLI)
    message(STATUS "ergo_pkg: requires ERGO_BUILD_PACKAGE_MANAGER — skipped")
endif()


# ---------------------------------------------------------------------------
# ergo_ui_layout — data-driven UI layout runtime with bind/update/emit APIs.
# Pictor-agnostic at module layer via RenderAdapter abstraction.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_UI_LAYOUT)
    add_library(ergo_ui_layout STATIC
        src/ui_layout/document.cpp
        src/ui_layout/json_codec.cpp
        src/ui_layout/layout_solver.cpp
        src/ui_layout/binding.cpp
        src/ui_layout/render_emitter.cpp
        src/ui_layout/hittest.cpp
    )
    target_include_directories(ergo_ui_layout PUBLIC include)
    target_link_libraries(ergo_ui_layout PUBLIC ergo_common ergo_io)
    if(MSVC)
        target_compile_options(ergo_ui_layout PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_ui_layout tests/ui_layout/test_ui_layout.cpp)
        target_link_libraries(test_ui_layout PRIVATE ergo_ui_layout ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_ui_layout PRIVATE /utf-8)
        endif()
        # Registered like every other module test. NOTE: with a multi-config
        # generator (VS) the test is config-scoped, so it is only discoverable
        # via `ctest -C <Release|Debug|...>`. A bare `ctest -R ui_layout`
        # reports "Not Run"/"No tests found" for the empty config — that is the
        # documented invocation (README: `ctest --test-dir build -C Release`),
        # not a registration bug.
        add_test(NAME test_ui_layout COMMAND test_ui_layout)
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_vector - SVG path parser + tessellation + extruded mesh + scene animation
# ---------------------------------------------------------------------------
if(ERGO_BUILD_VECTOR)
    add_library(ergo_vector STATIC
        src/vector/path.cpp
        src/vector/svg_parser.cpp
        src/vector/flatten.cpp
        src/vector/tessellator.cpp
        src/vector/extruder.cpp
        src/vector/vector_mesh.cpp
        src/vector/vector_scene.cpp
        src/vector/morph.cpp
        src/vector/bind.cpp
    )
    target_include_directories(ergo_vector PUBLIC include)
    target_include_directories(ergo_vector PRIVATE third_party)
    if(MSVC)
        target_compile_options(ergo_vector PUBLIC /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        foreach(NAME test_svg_parser test_mesh_build test_extrude test_morph test_scene_collect)
            add_executable(${NAME} tests/vector/${NAME}.cpp)
            target_link_libraries(${NAME} PRIVATE ergo_vector ergo_gtest_main)
            add_test(NAME ${NAME} COMMAND ${NAME})
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# ergo_tela_layer — an ergo_render layer drawing a tela::Runtime with Tela's GPU backend (spec/module/tela_layer.md).
# Moved out of the Studio so ergo_live_review_overlay can use it; the Studio keeps the old name as an alias.
# ergo_live_review_ui_kit / ergo_live_review_overlay — the live review over ergo_ui_kit and on ergo_render
# (spec/feature/module/live_review.md, ②d). Placed after ergo_render and ergo_ui_kit.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_TELA_LAYER AND TARGET Tela::Gpu AND TARGET ergo_render AND TARGET pictor AND TARGET glfw
   AND ERGO_RENDER_BACKEND_ENABLED)
    add_library(ergo_tela_layer STATIC src/tela_layer/tela_layer.cpp)
    target_include_directories(ergo_tela_layer PUBLIC include)
    target_link_libraries(ergo_tela_layer PUBLIC ergo_render pictor Tela::Gpu)
    if(MSVC)
        target_compile_options(ergo_tela_layer PRIVATE /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_executable(test_tela_layer tests/tela_layer/test_tela_layer.cpp)
        target_link_libraries(test_tela_layer PRIVATE ergo_tela_layer ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_tela_layer PRIVATE /utf-8)
        endif()
        add_test(NAME test_tela_layer COMMAND test_tela_layer)
    endif()
elseif(ERGO_BUILD_TELA_LAYER AND TARGET Tela::Gpu)
    message(STATUS "ergo_tela_layer: not built (needs ergo_render with the real Pictor path and GLFW)")
endif()

if(TARGET ergo_live_review)
    if(TARGET ergo_ui_kit)
        add_library(ergo_live_review_ui_kit STATIC
            src/live_review_ui_kit/ui_kit_nodes.cpp
            src/live_review_ui_kit/ui_kit_boundaries.cpp
            src/live_review_ui_kit/ui_kit_layout_editor.cpp)
        target_include_directories(ergo_live_review_ui_kit PUBLIC include PRIVATE src/live_review_ui_kit)
        target_link_libraries(ergo_live_review_ui_kit PUBLIC ergo_live_review ergo_ui_kit)
        if(ERGO_BUILD_TESTS)
            add_executable(test_live_review_ui_kit tests/live_review/test_ui_kit_provider.cpp)
            target_link_libraries(test_live_review_ui_kit PRIVATE ergo_live_review_ui_kit ergo_gtest_main)
            add_test(NAME test_live_review_ui_kit COMMAND test_live_review_ui_kit)
        endif()
    else()
        message(STATUS "ergo_live_review_ui_kit: not built (no ergo_ui_kit: ERGO_BUILD_UI_KIT=OFF)")
    endif()

    # The overlay's window- and GPU-free parts are tested without Vulkan or GLFW: the stroke dots, the capture
    # hand-over and the pixel order build into the test with the core; the GLFW router needs only GLFW's header.
    if(ERGO_BUILD_TESTS AND TARGET ergo_live_review_ui)
        add_executable(test_live_review_overlay_parts tests/live_review/test_overlay_parts.cpp
            src/live_review_overlay/stroke_dots.cpp
            src/live_review_overlay/capture_queue.cpp
            src/live_review_overlay/frame_pixels.cpp)
        target_include_directories(test_live_review_overlay_parts PRIVATE src/live_review_overlay)
        target_link_libraries(test_live_review_overlay_parts PRIVATE ergo_live_review ergo_gtest_main)
        add_test(NAME test_live_review_overlay_parts COMMAND test_live_review_overlay_parts)
    endif()
    if(ERGO_BUILD_TESTS AND TARGET glfw)
        add_executable(test_live_review_glfw_attach tests/live_review/test_glfw_attach.cpp
            src/live_review_overlay/glfw_router.cpp
            src/live_review_overlay/glfw_keys.cpp)
        target_include_directories(test_live_review_glfw_attach PRIVATE src/live_review_overlay
            $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
        target_link_libraries(test_live_review_glfw_attach PRIVATE ergo_live_review ergo_gtest_main)
        add_test(NAME test_live_review_glfw_attach COMMAND test_live_review_glfw_attach)
    endif()

    if(TARGET ergo_live_review_ui AND TARGET ergo_tela_layer)
        find_program(ERGO_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
    endif()
    if(TARGET ergo_live_review_ui AND TARGET ergo_tela_layer AND ERGO_GLSLC)
        # Pictor's ui_widget shaders for Tela's GPU backend and the stroke dots (the Studio compiles the same
        # ones next to its executable). Hosts pass this directory as Config::shader_dir.
        set(ERGO_LIVE_REVIEW_SHADER_DIR "${CMAKE_BINARY_DIR}/live_review/shaders")  # examples/ reads it
        get_target_property(_lr_pictor_src pictor SOURCE_DIR)
        set(_lr_spv)
        foreach(_stage vert frag)
            set(_in  "${_lr_pictor_src}/shaders/ui/ui_widget.${_stage}")
            set(_out "${ERGO_LIVE_REVIEW_SHADER_DIR}/ui_widget.${_stage}.spv")
            add_custom_command(OUTPUT "${_out}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${ERGO_LIVE_REVIEW_SHADER_DIR}"
                COMMAND "${ERGO_GLSLC}" "${_in}" -o "${_out}"
                DEPENDS "${_in}"
                COMMENT "ergo_live_review_overlay: ui_widget.${_stage} -> SPIR-V")
            list(APPEND _lr_spv "${_out}")
        endforeach()
        add_custom_target(ergo_live_review_shaders DEPENDS ${_lr_spv})

        add_library(ergo_live_review_overlay STATIC
            src/live_review_overlay/review_overlay.cpp
            src/live_review_overlay/stroke_dots.cpp
            src/live_review_overlay/overlay_capture.cpp
            src/live_review_overlay/capture_queue.cpp
            src/live_review_overlay/frame_pixels.cpp
            src/live_review_overlay/glfw_router.cpp
            src/live_review_overlay/glfw_keys.cpp
            src/live_review_overlay/glfw_attach.cpp)
        target_include_directories(ergo_live_review_overlay PUBLIC include
            PRIVATE src/live_review_ui src/live_review_overlay)
        target_link_libraries(ergo_live_review_overlay PUBLIC ergo_live_review_ui ergo_render
            PRIVATE ergo_tela_layer pictor glfw Tela::Core Tela::Gpu)
        add_dependencies(ergo_live_review_overlay ergo_live_review_shaders)
    elseif(TARGET ergo_live_review_ui)
        message(STATUS "ergo_live_review_overlay: not built (needs ergo_render with the real render path, pictor, glfw, "
                       "Tela::Gpu and glslc)")
    endif()
endif()

# ---------------------------------------------------------------------------
# examples/ — headless composition examples (consumers of the public targets,
# not modules; spec/setup/integrate-modules.md). ON by default only when Ergo
# is the top-level project, so a host's add_subdirectory(<ergo>) does not
# build them. Kept after every module target: examples/ tests if(TARGET ...).
# (PROJECT_IS_TOP_LEVEL needs CMake 3.21; the minimum here is 3.20.)
# ---------------------------------------------------------------------------
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_ergo_examples_default ON)
else()
    set(_ergo_examples_default OFF)
endif()
option(ERGO_BUILD_EXAMPLES "Build composition examples" ${_ergo_examples_default})
if(ERGO_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ---------------------------------------------------------------------------
# benchmarks/ — micro-benchmarks, opt-in via ERGO_BUILD_BENCHMARKS.
#
# Each benchmark is a standalone executable that uses the tiny harness in
# `benchmarks/bench_common.h` (no external benchmarking framework — we
# value zero-dep builds over richer reporting). Run manually; no CTest hook
# on purpose — benchmarks measure runtime variance, not correctness.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_BENCHMARKS)
    if(ERGO_BUILD_GPU_PARTICLE)
        add_executable(bench_particle_cpu benchmarks/bench_particle_cpu.cpp)
        target_include_directories(bench_particle_cpu PRIVATE benchmarks)
        target_link_libraries(bench_particle_cpu PRIVATE ergo_gpu_particle)

        add_executable(bench_curve benchmarks/bench_curve.cpp)
        target_include_directories(bench_curve PRIVATE benchmarks)
        target_link_libraries(bench_curve PRIVATE ergo_gpu_particle)
    endif()
endif()

# ---------------------------------------------------------------------------
# tests/thirdparty/ — smoke test for the managed dependency manager. Proves the
# fetched libraries (curl) link and run. Opt-in via
# -DERGO_BUILD_THIRDPARTY_SMOKE=ON (which forces ERGO_WITH_CURL on; see
# third_party/dependencies.cmake).
# ---------------------------------------------------------------------------
if(ERGO_BUILD_TESTS AND ERGO_BUILD_THIRDPARTY_SMOKE)
    add_executable(test_thirdparty_deps tests/thirdparty/deps_smoke.cpp)
    target_link_libraries(test_thirdparty_deps PRIVATE ergo_thirdparty ergo_gtest_main)
    add_test(NAME test_thirdparty_deps COMMAND test_thirdparty_deps)
endif()

# tests/test_module_catalog.cmake — module_list.{md,yaml} / README / config-reference
# / tools/ergo plugin docs / spec/domains / spec links against the code (cmake -P,
# no compiler). Ergo's own checkout only: it says nothing about a host's build.
if(ERGO_BUILD_TESTS AND _ergo_top)
    add_test(NAME test_module_catalog
        COMMAND ${CMAKE_COMMAND} -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_module_catalog.cmake)
endif()

# ---------------------------------------------------------------------------
# tests/packages/ — package hub rule tests (cmake -P, no compiler needed), the
# M0 invariance configure test (C-5) and the S2 route tests on fake packages
# (git repositories created by the test). See spec/data/ergo-packages.md.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_TESTS)
    foreach(NAME manifest rules cycles features report acquire host_declaration host_defaults
                 watch_notice)
        add_test(NAME test_packages_${NAME}
            COMMAND ${CMAKE_COMMAND}
                -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/${NAME}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_${NAME}.cmake)
    endforeach()
    add_test(NAME test_packages_m0_invariance
        COMMAND ${CMAKE_COMMAND}
            -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/m0_invariance
            -DERGO_TEST_GENERATOR=${CMAKE_GENERATOR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_m0_invariance.cmake)
    find_package(Git QUIET)
    if(GIT_EXECUTABLE)
        add_test(NAME test_packages_hub_routes
            COMMAND ${CMAKE_COMMAND}
                -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/hub_routes
                -DERGO_TEST_GENERATOR=${CMAKE_GENERATOR}
                -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_hub_routes.cmake)
        # W1 (spec/feature/package-manager.md §7): host declarations on a
        # configure, the bootstrap's search order, and prefetch -> offline
        # route 5. Fake repositories are created by the tests (no network).
        # host_use: the declaration's use / optional / features as configure
        # defaults (Ludellus-Native L1-L3 on a fake host and a fake Ergo).
        foreach(NAME host_configure bootstrap prefetch host_use)
            add_test(NAME test_packages_${NAME}
                COMMAND ${CMAKE_COMMAND}
                    -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                    -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/${NAME}
                    -DERGO_TEST_GENERATOR=${CMAKE_GENERATOR}
                    -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_${NAME}.cmake)
        endforeach()
    endif()
endif()

# ---------------------------------------------------------------------------
# Host-facing target finish (keep last: walks every ergo_* library defined
# above). Ergo::<name> aliases, the C++ standard (cxx_std_17, ergo_math 20)
# and MSVC /utf-8 as usage requirements. See cmake/ErgoTargets.cmake.
# ---------------------------------------------------------------------------
include("${CMAKE_CURRENT_LIST_DIR}/cmake/ErgoTargets.cmake")
ergo_finalize_targets()

# Host consumption tests: a real compiled host project add_subdirectory()s this
# checkout (C++14 host, BUILD_SHARED_LIBS=ON, Ergo:: names, a SHARED plugin,
# configure-time module requirements) and keeps its cache values with managed
# curl ON (fake curl source, no network).
if(ERGO_BUILD_TESTS)
    set(_ergo_host_test_args
        -DERGO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DERGO_TEST_GENERATOR=${CMAKE_GENERATOR}
        -DERGO_TEST_PLATFORM=${CMAKE_GENERATOR_PLATFORM}
        -DERGO_TEST_TOOLSET=${CMAKE_GENERATOR_TOOLSET}
        -DERGO_TEST_INSTANCE=${CMAKE_GENERATOR_INSTANCE}
        -DERGO_TEST_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DERGO_TEST_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        -DERGO_TEST_CXX_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER})
    add_test(NAME test_host_consume
        COMMAND ${CMAKE_COMMAND} ${_ergo_host_test_args}
            -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/packages/host_consume
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packages/test_host_consume.cmake)
    set_tests_properties(test_host_consume PROPERTIES LABELS host TIMEOUT 900)
    add_test(NAME test_host_cache_isolation
        COMMAND ${CMAKE_COMMAND} ${_ergo_host_test_args}
            -DERGO_TEST_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests/thirdparty/host_cache_isolation
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/thirdparty/test_host_cache_isolation.cmake)
    set_tests_properties(test_host_cache_isolation PROPERTIES LABELS host TIMEOUT 600)
    unset(_ergo_host_test_args)
endif()

if(ERGO_CXX_BASELINE)
    ludiars_cxx_check_targets(PREFIX ergo_ MODE WARNING)
endif()

# ---------------------------------------------------------------------------
# Ergo Studio app — spec/plan/2026-11-05-ergo-studio-native.md
#   ergo_studio_shell : window (GLFW) + Vulkan + Pictor UIRenderer + text overlay
#   ergo_studio       : the executable (build/studio/ergo_studio.exe)
# Placed after ergo_render. Without the real render path the executable still
# builds as a headless server (no window) and says so at configure time.
# ---------------------------------------------------------------------------
if(ERGO_BUILD_STUDIO AND TARGET ergo_studio_plugins AND TARGET ergo_studio_views AND NOT TARGET ergo_studio_web)
    message(STATUS "ergo_studio: not built — its web server needs Portus C++ (-DERGO_PORTUS_SOURCE_DIR=<Portus>/cpp)")
endif()
if(ERGO_BUILD_STUDIO AND TARGET ergo_studio_plugins AND TARGET ergo_studio_views AND TARGET ergo_studio_web)
    set(ERGO_STUDIO_OUT "${CMAKE_BINARY_DIR}/studio")
    set(_ergo_studio_shell OFF)
    if(TARGET pictor AND TARGET ergo_render AND TARGET glfw AND ERGO_RENDER_BACKEND_ENABLED)
        set(_ergo_studio_shell ON)
    endif()

    if(_ergo_studio_shell)
        find_program(ERGO_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        if(NOT ERGO_GLSLC)
            message(FATAL_ERROR "ergo_studio: glslc not found (install the Vulkan SDK or set ERGO_GLSLC). No silent fallback.")
        endif()
        add_library(ergo_studio_shell STATIC
            src/studio/shell/font_atlas.cpp
            src/studio/shell/studio_window.cpp
            src/studio/shell/text_canvas.cpp
            src/studio/shell/ui_layer.cpp
        )
        target_include_directories(ergo_studio_shell PUBLIC include)
        target_link_libraries(ergo_studio_shell PUBLIC ergo_studio_ui ergo_render pictor glfw)
        target_compile_features(ergo_studio_shell PUBLIC cxx_std_20)
        if(MSVC)
            target_compile_options(ergo_studio_shell PRIVATE /utf-8)
        endif()

        if(ERGO_BUILD_TESTS)
            add_executable(test_studio_shell_text tests/studio/test_studio_shell_text.cpp)
            target_link_libraries(test_studio_shell_text PRIVATE ergo_studio_shell ergo_gtest_main)
            if(MSVC)
                target_compile_options(test_studio_shell_text PRIVATE /utf-8)
            endif()
            add_test(NAME test_studio_shell_text COMMAND test_studio_shell_text)
        endif()

        # UIRenderer's shaders, compiled next to the executable (shaders/).
        get_target_property(_pictor_src pictor SOURCE_DIR)
        set(_ergo_studio_spv)
        foreach(_stage vert frag)
            set(_in  "${_pictor_src}/shaders/ui/ui_widget.${_stage}")
            set(_out "${ERGO_STUDIO_OUT}/shaders/ui_widget.${_stage}.spv")
            add_custom_command(OUTPUT "${_out}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${ERGO_STUDIO_OUT}/shaders"
                COMMAND "${ERGO_GLSLC}" "${_in}" -o "${_out}"
                DEPENDS "${_in}"
                COMMENT "ergo_studio: ui_widget.${_stage} -> SPIR-V")
            list(APPEND _ergo_studio_spv "${_out}")
        endforeach()
        add_custom_target(ergo_studio_shaders DEPENDS ${_ergo_studio_spv})

        # ergo_studio_tela_window : the window on Tela's GPU backend (replaces the ui_kit drawing
        # when Tela is there; the same shaders).
        if(TARGET ergo_studio_tela AND TARGET ergo_tela_layer)
            add_library(ergo_studio_tela_window STATIC
                src/studio/tela/glfw_tela_input.cpp
                src/studio/tela/tela_window.cpp
            )
            target_include_directories(ergo_studio_tela_window PUBLIC include)
            target_link_libraries(ergo_studio_tela_window PUBLIC ergo_studio_tela ergo_tela_layer ergo_render pictor glfw Tela::Gpu)
            if(WIN32)
                target_sources(ergo_studio_tela_window PRIVATE src/studio/tela/game_window_preview.cpp)
                target_link_libraries(ergo_studio_tela_window PRIVATE dwmapi)
            endif()
            target_compile_definitions(ergo_studio_tela_window PRIVATE NOMINMAX)
            if(MSVC)
                target_compile_options(ergo_studio_tela_window PRIVATE /utf-8)
            endif()
        endif()
    else()
        message(STATUS "ergo_studio: no real render path (pictor / ergo_render / glfw) — building the headless server only")
    endif()

    add_executable(ergo_studio
        tools/studio/builtin_plugins.cpp
        tools/studio/lesson_variables.cpp
        tools/studio/main.cpp
        tools/studio/studio_settings.cpp
    )
    target_include_directories(ergo_studio PRIVATE tools/studio)
    target_link_libraries(ergo_studio PRIVATE ergo_studio_views ergo_studio_plugins ergo_studio_host ergo_studio_net
                                              ergo_studio_ingress ergo_studio_web)
    if(TARGET ergo_studio_sonus_view)
        target_link_libraries(ergo_studio PRIVATE ergo_studio_sonus_view)
        target_compile_definitions(ergo_studio PRIVATE ERGO_STUDIO_HAS_SONUS=1)
    endif()
    ergo_hardening_mark_network(ergo_studio)
    if(_ergo_studio_shell)
        target_link_libraries(ergo_studio PRIVATE ergo_studio_shell ergo_studio_views)
        target_compile_definitions(ergo_studio PRIVATE ERGO_STUDIO_HAS_SHELL=1)
        add_dependencies(ergo_studio ergo_studio_shaders)
    endif()
    if(TARGET ergo_studio_tela)
        target_sources(ergo_studio PRIVATE tools/studio/native_pf_scenes.cpp tools/studio/native_scene_workspace.cpp tools/studio/scene_preview_raster.cpp)
        target_link_libraries(ergo_studio PRIVATE ergo_studio_tela)
        target_compile_definitions(ergo_studio PRIVATE ERGO_STUDIO_HAS_TELA=1)
    endif()
    if(TARGET ergo_studio_tela_window)
        target_link_libraries(ergo_studio PRIVATE ergo_studio_tela_window)
        target_compile_definitions(ergo_studio PRIVATE ERGO_STUDIO_HAS_TELA_WINDOW=1)
        if(TARGET Lorica::boundary)
            add_library(ergo_studio_asset_preview STATIC
                tools/studio/plugins/asset_import/preview_gpu.cpp
                tools/studio/plugins/asset_import/preview_surface.cpp
                tools/studio/plugins/asset_import/preview_window.cpp
                src/custos/png_writer.cpp)
            target_include_directories(ergo_studio_asset_preview PRIVATE include src/custos)
            target_compile_definitions(ergo_studio_asset_preview PRIVATE NOMINMAX)
            target_link_libraries(ergo_studio_asset_preview PRIVATE pictor glfw Lorica::boundary ergo_studio_plugins)
            if(MSVC)
                target_compile_options(ergo_studio_asset_preview PRIVATE /utf-8)
            endif()
            target_link_libraries(ergo_studio PRIVATE ergo_studio_asset_preview)
            target_compile_definitions(ergo_studio PRIVATE ERGO_STUDIO_HAS_ASSET_PREVIEW=1)
            set(_asset_preview_spv)
            foreach(_shader asset_preview.vert asset_preview.frag
                             asset_preview_line.vert asset_preview_line.frag
                             asset_preview_face.vert asset_preview_face.tesc
                             asset_preview_face.tese)
                set(_in "${CMAKE_CURRENT_SOURCE_DIR}/tools/studio/plugins/asset_import/${_shader}")
                set(_out "${ERGO_STUDIO_OUT}/shaders/${_shader}.spv")
                add_custom_command(OUTPUT "${_out}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${ERGO_STUDIO_OUT}/shaders"
                    COMMAND "${ERGO_GLSLC}" "${_in}" -o "${_out}"
                    DEPENDS "${_in}" VERBATIM)
                list(APPEND _asset_preview_spv "${_out}")
            endforeach()
            add_custom_target(ergo_studio_asset_preview_shaders DEPENDS ${_asset_preview_spv})
            add_dependencies(ergo_studio ergo_studio_asset_preview_shaders)
        endif()
    endif()
    if(MSVC)
        target_compile_options(ergo_studio PRIVATE /utf-8)
    endif()
    # The shipped domains (spec/feature/tool/domains.md): <exe dir>/domains/*.json.
    add_custom_command(TARGET ergo_studio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/tools/studio/domains"
                "${ERGO_STUDIO_OUT}/domains")
    # SDK for external packs (built at install time against plugin_abi.h, design J6).
    add_custom_command(TARGET ergo_studio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${ERGO_STUDIO_OUT}/sdk/include/ergo/studio"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/include/ergo/studio/plugin_abi.h"
                "${ERGO_STUDIO_OUT}/sdk/include/ergo/studio/plugin_abi.h")
    if(ERGO_BUILD_TESTS)
        # ergo_studio's command line (--help / --headless / unknown options) and environment.
        add_executable(test_studio_settings
            tests/studio/test_studio_settings.cpp
            tools/studio/studio_settings.cpp
        )
        target_include_directories(test_studio_settings PRIVATE tools/studio)
        target_link_libraries(test_studio_settings PRIVATE ergo_studio_plugins ergo_studio_ingress ergo_gtest_main)
        if(MSVC)
            target_compile_options(test_studio_settings PRIVATE /utf-8)
        endif()
        add_test(NAME test_studio_settings COMMAND test_studio_settings)
    endif()
    set_target_properties(ergo_studio PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${ERGO_STUDIO_OUT}"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${ERGO_STUDIO_OUT}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${ERGO_STUDIO_OUT}"
        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${ERGO_STUDIO_OUT}")
endif()

# ---------------------------------------------------------------------------
# ERGO_MODULE_SET=mechanics: the link-closure check on the CMake graph (configure
# error on a graphics / audio / network dependency) and the probe executable whose
# imports are checked at test time. Before the Lorica walk so the probe is hardened.
# See cmake/ErgoModuleSets.cmake, cmake/ErgoMechanicsChecks.cmake.
# ---------------------------------------------------------------------------
ergo_module_set_verify()
include(cmake/ErgoMechanicsChecks.cmake)
ergo_mechanics_add_checks()

# ---------------------------------------------------------------------------
# Fuzz entry points of the parsers that read untrusted bytes: fixed-input
# regression tests always (with ERGO_BUILD_TESTS), libFuzzer binaries with
# ERGO_BUILD_FUZZERS=ON (Clang). See cmake/ErgoFuzz.cmake.
# ---------------------------------------------------------------------------
include(ErgoFuzz)
if(TARGET ergo_studio_net)
    ergo_add_fuzz_entry(studio_net SOURCE tests/studio/fuzz_studio_net.cpp LIBS ergo_studio_net
        CORPUS tests/studio/fuzz_corpus/studio_net)
endif()
ergo_add_fuzz_entry(json_min SOURCE tests/common/fuzz_json_min.cpp LIBS ergo_common
    CORPUS tests/common/fuzz_corpus/json_min)
if(TARGET ergo_custos)
    ergo_add_fuzz_entry(custos_request_head SOURCE tests/custos/fuzz_request_head.cpp LIBS ergo_custos
        CORPUS tests/custos/fuzz_corpus/request_head)
endif()
if(TARGET ergo_vector)
    ergo_add_fuzz_entry(vector_svg SOURCE tests/vector/fuzz_svg_parser.cpp LIBS ergo_vector
        CORPUS tests/vector/fuzz_corpus/svg_parser)
endif()
if(TARGET ergo_shuriken_migrator)
    ergo_add_fuzz_entry(shuriken_prefab SOURCE tests/shuriken_migrator/fuzz_prefab_yaml.cpp LIBS ergo_shuriken_migrator
        CORPUS tests/shuriken_migrator/fuzz_corpus/prefab_yaml)
endif()

# ---------------------------------------------------------------------------
# "Is Lorica really on the build?" tests: the probe executables are defined
# here so the walk below hardens them like any other target; the checks that
# read the finished build come after it. See cmake/ErgoHardeningChecks.cmake.
# ---------------------------------------------------------------------------
include(ErgoHardeningChecks)
if(ERGO_BUILD_TESTS)
    ergo_hardening_add_probe_tests()
endif()

# ---------------------------------------------------------------------------
# Lorica on every target compiled above (keep last). See cmake/ErgoHardening.cmake.
# ---------------------------------------------------------------------------
ergo_harden_targets()
if(ERGO_BUILD_TESTS)
    ergo_hardening_add_build_checks(${_ergo_top})
endif()
