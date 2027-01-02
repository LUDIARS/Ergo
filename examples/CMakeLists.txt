# ---------------------------------------------------------------------------
# examples/ — headless composition examples. They are consumers of the public
# ergo_* targets (like a host game), not modules.
# Included from the top-level CMakeLists.txt after every module target, so the
# if(TARGET ...) checks below see the final module set. A missing module skips
# the example with a STATUS line (never silently).
# ---------------------------------------------------------------------------

# compose_loop — one per-frame loop wiring input / character / actor / cast /
# world_time / health / combo_counter / score / timing_judge / blackboard /
# log / frame / profile / bind / audio (spec/setup/integrate-modules.md).
add_subdirectory(sonus_shibuya_reel)
add_subdirectory(sonus_web_audio)

set(_compose_loop_needs
    ergo_input ergo_character ergo_actor ergo_bind ergo_cast ergo_world_time
    ergo_health ergo_combo_counter ergo_score ergo_timing_judge ergo_blackboard
    ergo_log ergo_frame ergo_profile ergo_audio)
set(_compose_loop_missing "")
foreach(_tgt IN LISTS _compose_loop_needs)
    if(NOT TARGET ${_tgt})
        list(APPEND _compose_loop_missing ${_tgt})
    endif()
endforeach()

if(_compose_loop_missing)
    list(JOIN _compose_loop_missing ", " _compose_loop_missing_str)
    message(STATUS "skip example compose_loop: needs ${_compose_loop_missing_str}")
else()
    add_executable(ergo_example_compose_loop compose_loop/main.cpp)
    target_link_libraries(ergo_example_compose_loop PRIVATE ${_compose_loop_needs})
    # Several module headers contain non-ASCII comments; MSVC reads BOM-less
    # UTF-8 as the system code page without /utf-8 (spec/setup/build-cpp.md).
    if(MSVC)
        target_compile_options(ergo_example_compose_loop PRIVATE /utf-8)
    endif()

    if(ERGO_BUILD_TESTS)
        add_test(NAME example_compose_loop COMMAND ergo_example_compose_loop --check)
        # The trace run writes compose_loop.trace.json; the follow-up test
        # parses it (string(JSON), no Python) so CI proves it is valid JSON
        # with a traceEvents array the ergo_studio profile plugin can load.
        set(_compose_loop_trace ${CMAKE_CURRENT_BINARY_DIR}/compose_loop.trace.json)
        add_test(NAME example_compose_loop_trace
                 COMMAND ergo_example_compose_loop --check --trace ${_compose_loop_trace})
        set_tests_properties(example_compose_loop_trace PROPERTIES
                             FIXTURES_SETUP ergo_example_compose_loop_trace)
        add_test(NAME example_compose_loop_trace_json
                 COMMAND ${CMAKE_COMMAND} -DTRACE=${_compose_loop_trace}
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/check_trace.cmake)
        set_tests_properties(example_compose_loop_trace_json PROPERTIES
                             FIXTURES_REQUIRED ergo_example_compose_loop_trace)
    endif()
endif()

# figure_stage — a model exported with its own look (.ergofig) in an Ergo frame loop
# (examples/figure_stage/README.md): window, orbit camera, live reload, --shot for a picture.
if(TARGET ergo_figure_render AND NOT TARGET glfw)
    find_package(glfw3 QUIET)  # Pictor found a system GLFW: its imported target stays in Pictor's scope
endif()
if(TARGET ergo_figure_render AND TARGET glfw)
    add_executable(ergo_example_figure_stage
        figure_stage/main.cpp
        figure_stage/frame_png.cpp)
    target_link_libraries(ergo_example_figure_stage PRIVATE ergo_figure_render ergo_io glfw)
    if(MSVC)
        target_compile_options(ergo_example_figure_stage PRIVATE /utf-8)
    endif()
else()
    message(STATUS "skip example figure_stage: needs ergo_figure_render and glfw")
endif()

# lesson_action_feel — the Odeum lesson's sample game (spec/feature/tool/lesson-action-game.md):
# core/ = the pure arena game (hit stop through ergo_world_time, HP through ergo_health, score / combo through
# ergo_score / ergo_combo_counter), terminal/ = the playable terminal front-end, the rest = the executable
# (headless --auto with the Studio link through ergo_bind, --play, --check).
set(_lesson_feel_needs ergo_bind ergo_world_time ergo_health ergo_score ergo_combo_counter)
set(_lesson_feel_missing "")
foreach(_tgt IN LISTS _lesson_feel_needs)
    if(NOT TARGET ${_tgt})
        list(APPEND _lesson_feel_missing ${_tgt})
    endif()
endforeach()

if(_lesson_feel_missing)
    list(JOIN _lesson_feel_missing ", " _lesson_feel_missing_str)
    message(STATUS "skip example lesson_action_feel: needs ${_lesson_feel_missing_str}")
else()
    set(_lf lesson_action_feel)
    add_library(ergo_example_lesson_action_feel_core STATIC
        ${_lf}/core/action_game.cpp
        ${_lf}/core/autopilot.cpp
        ${_lf}/core/boss_blur.cpp
        ${_lf}/core/boss_brain.cpp
        ${_lf}/core/combat_rules.cpp
        ${_lf}/core/combat_settings.cpp
        ${_lf}/core/effect_observations.cpp
        ${_lf}/core/enemy_brain.cpp
        ${_lf}/core/feel_effects.cpp
        ${_lf}/core/motion_blur.cpp
        ${_lf}/core/presentation.cpp
        ${_lf}/core/session.cpp
        ${_lf}/core/wave_plan.cpp)
    target_include_directories(ergo_example_lesson_action_feel_core PUBLIC ${_lf}/core)
    target_link_libraries(ergo_example_lesson_action_feel_core
        PUBLIC ergo_world_time ergo_health ergo_score ergo_combo_counter)

    if(WIN32)
        set(_lesson_play ${_lf}/graphical_mode.cpp ${_lf}/windows/arena_renderer.cpp ${_lf}/windows/arena_window.cpp
            ${_lf}/experiment_controls.cpp ${_lf}/runtime/rule_module.cpp)
    else()
        set(_lesson_play ${_lf}/play_mode.cpp)
    endif()
    add_library(ergo_example_lesson_action_feel_terminal STATIC
        ${_lf}/terminal/ansi_frame.cpp
        ${_lf}/terminal/key_bindings.cpp
        ${_lf}/terminal/key_decoder.cpp
        ${_lf}/terminal/move_latch.cpp
        ${_lf}/terminal/screen.cpp
        ${_lf}/terminal/raw_terminal.cpp
        ${_lf}/terminal/screen_effects.cpp)
    target_include_directories(ergo_example_lesson_action_feel_terminal PUBLIC ${_lf})
    target_link_libraries(ergo_example_lesson_action_feel_terminal PUBLIC ergo_example_lesson_action_feel_core)

    add_library(ergo_example_lesson_action_feel_app STATIC
        ${_lf}/check_mode.cpp
        ${_lf}/frame_pacer.cpp
        ${_lf}/headless_mode.cpp
        ${_lf}/lesson_bindings.cpp
        ${_lf}/options.cpp
        ${_lf}/experiment_presets.cpp
        ${_lesson_play}
        ${_lf}/settings_watch.cpp)
    target_include_directories(ergo_example_lesson_action_feel_app PUBLIC ${_lf})
    target_link_libraries(ergo_example_lesson_action_feel_app
        PUBLIC ergo_example_lesson_action_feel_core ergo_example_lesson_action_feel_terminal ergo_bind)
    if(WIN32)
        target_compile_definitions(ergo_example_lesson_action_feel_app PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
        target_link_libraries(ergo_example_lesson_action_feel_app PRIVATE gdiplus user32 gdi32)
    endif()

    add_executable(ergo_example_lesson_action_feel ${_lf}/main.cpp)
    target_link_libraries(ergo_example_lesson_action_feel PRIVATE ergo_example_lesson_action_feel_app)
    if(WIN32)
        add_library(lesson_rules SHARED ${_lf}/live_rules/lesson_rules.cpp)
        target_compile_definitions(lesson_rules PRIVATE NOMINMAX)
        target_compile_options(lesson_rules PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
        add_dependencies(ergo_example_lesson_action_feel lesson_rules)
    endif()
    if(MSVC)
        foreach(_t ergo_example_lesson_action_feel_core ergo_example_lesson_action_feel_terminal
                   ergo_example_lesson_action_feel_app ergo_example_lesson_action_feel)
            target_compile_options(${_t} PRIVATE /utf-8)
        endforeach()
    endif()

    if(ERGO_BUILD_TESTS)
        add_executable(test_lesson_action_feel
            ${_lf}/tests/test_action_game.cpp
            ${_lf}/tests/test_boss.cpp
            ${_lf}/tests/test_combat_rules.cpp
            ${_lf}/tests/test_rule_policy.cpp
            ${_lf}/tests/test_presentation.cpp
            ${_lf}/tests/test_wave_plan.cpp)
        target_link_libraries(test_lesson_action_feel PRIVATE ergo_example_lesson_action_feel_core ergo_gtest_main)
        add_test(NAME test_lesson_action_feel COMMAND test_lesson_action_feel)

        add_executable(test_lesson_action_feel_frontend
            ${_lf}/tests/test_options.cpp
            ${_lf}/tests/test_experiment_presets.cpp
            ${_lf}/tests/test_terminal_effects.cpp
            ${_lf}/tests/test_terminal_input.cpp
            ${_lf}/tests/test_terminal_screen.cpp)
        target_link_libraries(test_lesson_action_feel_frontend PRIVATE ergo_example_lesson_action_feel_app ergo_gtest_main)
        add_test(NAME test_lesson_action_feel_frontend COMMAND test_lesson_action_feel_frontend)

        add_test(NAME example_lesson_action_feel COMMAND ergo_example_lesson_action_feel --check)
    endif()
endif()

# live_review_demo — a window to try the live review by hand (examples/live_review_demo/README.md):
# ergo_world_time + ergo_input (InputSystemGate) + ergo_live_review_overlay + ergo_live_review_ui_kit.
# The window needs the overlay (ergo_render, Pictor, GLFW, Tela::Gpu); --check runs without a window and is a test.
set(_lr_demo_needs
    ergo_world_time ergo_input ergo_ui_kit ergo_live_review_input ergo_live_review_ui_kit
    ergo_live_review_overlay ergo_common)
set(_lr_demo_missing "")
foreach(_tgt IN LISTS _lr_demo_needs)
    if(NOT TARGET ${_tgt})
        list(APPEND _lr_demo_missing ${_tgt})
    endif()
endforeach()
if(_lr_demo_missing)
    list(JOIN _lr_demo_missing ", " _lr_demo_missing_str)
    message(STATUS "skip example live_review_demo: needs ${_lr_demo_missing_str}")
else()
    add_executable(ergo_example_live_review_demo
        live_review_demo/main.cpp
        live_review_demo/demo_settings.cpp
        live_review_demo/demo_scene.cpp
        live_review_demo/demo_host.cpp
        live_review_demo/check_mode.cpp
        live_review_demo/scene_layer.cpp
        live_review_demo/window_mode.cpp)
    target_link_libraries(ergo_example_live_review_demo PRIVATE ${_lr_demo_needs} ergo_render pictor glfw)
    target_compile_definitions(ergo_example_live_review_demo PRIVATE
        "LR_DEMO_SHADER_DIR=\"${ERGO_LIVE_REVIEW_SHADER_DIR}\"")
    if(TARGET ergo_live_review_http)
        target_link_libraries(ergo_example_live_review_demo PRIVATE ergo_live_review_http)
        target_compile_definitions(ergo_example_live_review_demo PRIVATE LR_DEMO_HAS_HTTP=1)
    endif()
    if(MSVC)
        target_compile_options(ergo_example_live_review_demo PRIVATE /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_test(NAME example_live_review_demo_check COMMAND ergo_example_live_review_demo --check)
        set_tests_properties(example_live_review_demo_check PROPERTIES
                             WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    endif()
endif()

# situation_stage — situations and staging on a fictional harbor, without a window
# (examples/situation_stage/README.md): a fixed list of facts through ergo_situation's runtime, then
# three stage recipes staged twice with their reports side by side. --studio connects to Ergo Studio
# when ergo_situation_link is built.
set(_situation_stage_needs ergo_situation ergo_situation_stage ergo_scene ergo_cast ergo_blackboard)
set(_situation_stage_missing "")
foreach(_tgt IN LISTS _situation_stage_needs)
    if(NOT TARGET ${_tgt})
        list(APPEND _situation_stage_missing ${_tgt})
    endif()
endforeach()
if(_situation_stage_missing)
    list(JOIN _situation_stage_missing ", " _situation_stage_missing_str)
    message(STATUS "skip example situation_stage: needs ${_situation_stage_missing_str}")
else()
    add_executable(ergo_example_situation_stage
        situation_stage/main.cpp
        situation_stage/harbor_world.cpp
        situation_stage/session.cpp
        situation_stage/scripted_run.cpp
        situation_stage/studio_mode.cpp)
    target_link_libraries(ergo_example_situation_stage PRIVATE ${_situation_stage_needs})
    target_compile_definitions(ergo_example_situation_stage PRIVATE
        "SITUATION_EXAMPLE_DATA_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/situation_stage/data\"")
    if(TARGET ergo_situation_link)
        target_link_libraries(ergo_example_situation_stage PRIVATE ergo_situation_link)
        target_compile_definitions(ergo_example_situation_stage PRIVATE SITUATION_EXAMPLE_HAS_LINK=1)
    endif()
    if(MSVC)
        target_compile_options(ergo_example_situation_stage PRIVATE /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_test(NAME example_situation_stage_check COMMAND ergo_example_situation_stage --check)
    endif()
endif()

# situation_observe — keeps a trace of a scripted walk through the fictional harbor with
# ergo_situation_trace (examples/situation_observe/README.md). ergo_situation_cli --check analyses the
# trace that is kept in data/.
if(NOT TARGET ergo_situation_trace)
    message(STATUS "skip example situation_observe: needs ergo_situation_trace")
else()
    add_executable(ergo_example_situation_observe
        situation_observe/main.cpp
        situation_observe/harbor_walk.cpp
        situation_observe/tiny_png.cpp)
    target_link_libraries(ergo_example_situation_observe PRIVATE ergo_situation_trace)
    target_compile_definitions(ergo_example_situation_observe PRIVATE
        "SITUATION_OBSERVE_DATA_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/situation_observe/data\"")
    if(MSVC)
        target_compile_options(ergo_example_situation_observe PRIVATE /utf-8)
    endif()
    if(ERGO_BUILD_TESTS)
        add_test(NAME example_situation_observe_check COMMAND ergo_example_situation_observe --check)
    endif()
endif()
