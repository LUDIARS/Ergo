# sonus_web_audio — ergo_audio's Sonus backend in the browser (spec/module/audio_sonus.md).
# Emscripten only: emcmake cmake with -DERGO_AUDIO_BACKEND=sonus -DERGO_SONUS_DIR=<Sonus>
# -DCMAKE_CXX_FLAGS=-pthread (see README.md). Output: ergo_example_sonus_web_audio.html / .js / .wasm.
if(NOT EMSCRIPTEN OR NOT TARGET ergo_audio OR NOT ERGO_AUDIO_BACKEND STREQUAL "sonus")
    message(STATUS "skip example sonus_web_audio: needs an Emscripten build of ergo_audio with Sonus")
    return()
endif()

add_executable(ergo_example_sonus_web_audio main.cpp tone_wav.cpp)
target_link_libraries(ergo_example_sonus_web_audio PRIVATE ergo_audio)
set_target_properties(ergo_example_sonus_web_audio PROPERTIES SUFFIX ".html")

# The build check (contract C-22): valid wasm, Sonus' Web Audio output path, pthread pool.
find_program(ERGO_WEB_AUDIO_NODE node)
if(ERGO_BUILD_TESTS AND ERGO_WEB_AUDIO_NODE)
    add_test(NAME example_sonus_web_audio_build
        COMMAND "${ERGO_WEB_AUDIO_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/verify_web_build.mjs"
            "$<TARGET_FILE_DIR:ergo_example_sonus_web_audio>")
    set_tests_properties(example_sonus_web_audio_build PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
