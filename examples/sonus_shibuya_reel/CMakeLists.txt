if(NOT WIN32 OR NOT TARGET ergo_audio OR NOT TARGET Sonus::sonus OR
   NOT TARGET sonus_physics OR NOT TARGET sonus-build OR
   NOT ERGO_AUDIO_BACKEND STREQUAL "sonus")
    message(STATUS "skip example sonus_shibuya_reel: needs Windows and ergo_audio with Sonus")
    return()
endif()

enable_language(C)
find_program(REEL_NODE node)
add_executable(ergo_example_shibuya_audio audio_main.cpp record_audio.cpp reel_bank.cpp soundscape.cpp wave.cpp)
target_link_libraries(ergo_example_shibuya_audio PRIVATE ergo_audio Sonus::sonus sonus_physics winmm)
add_dependencies(ergo_example_shibuya_audio sonus-build)
target_compile_options(ergo_example_shibuya_audio PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
if(ERGO_BUILD_TESTS AND REEL_NODE)
    add_test(NAME example_shibuya_audio
        COMMAND "${REEL_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/verify_reel.mjs"
            audio "$<TARGET_FILE:ergo_example_shibuya_audio>" "$<TARGET_FILE:sonus-build>")
    add_test(NAME example_shibuya_city
        COMMAND "${REEL_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/verify_reel.mjs" city)
    set_tests_properties(example_shibuya_audio example_shibuya_city PROPERTIES
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()

if(NOT TARGET Pictor::sharc_vulkan OR NOT TARGET glfw)
    message(STATUS "skip example sonus_shibuya_reel video: needs Pictor SHaRC Vulkan and GLFW")
    return()
endif()
find_path(ERGO_REEL_LORICA_INCLUDE_DIR lorica/input_budget.hpp)
if(NOT ERGO_REEL_LORICA_INCLUDE_DIR)
    message(STATUS "skip example sonus_shibuya_reel video: set ERGO_REEL_LORICA_INCLUDE_DIR to Lorica/include")
    return()
endif()

add_executable(ergo_example_shibuya_video video_main.cpp city_mesh.cpp sharc_capture.cpp street_activity.cpp)
target_link_libraries(ergo_example_shibuya_video PRIVATE Pictor::sharc_vulkan glfw)
target_include_directories(ergo_example_shibuya_video PRIVATE "${ERGO_REEL_LORICA_INCLUDE_DIR}")
target_compile_options(ergo_example_shibuya_video PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
get_target_property(_pictor_binary pictor BINARY_DIR)
target_compile_definitions(ergo_example_shibuya_video PRIVATE REEL_SHADERS="${_pictor_binary}/shaders")
