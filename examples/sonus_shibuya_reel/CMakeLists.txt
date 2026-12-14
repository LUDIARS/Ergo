if(NOT WIN32 OR NOT TARGET ergo_audio OR NOT TARGET Sonus::sonus OR
   NOT TARGET sonus-build OR
   NOT ERGO_AUDIO_BACKEND STREQUAL "sonus")
    message(STATUS "skip example sonus_shibuya_reel: needs Windows and ergo_audio with Sonus")
    return()
endif()

enable_language(C)
find_program(REEL_NODE node)
add_executable(ergo_example_shibuya_audio audio_main.cpp record_audio.cpp reel_bank.cpp soundscape.cpp wave.cpp)
target_link_libraries(ergo_example_shibuya_audio PRIVATE ergo_audio Sonus::sonus winmm)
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

add_executable(ergo_example_shibuya_video
    video_main.cpp city_mesh.cpp sharc_capture.cpp street_activity.cpp street_geometry.cpp)
target_link_libraries(ergo_example_shibuya_video PRIVATE Pictor::sharc_vulkan glfw)
target_include_directories(ergo_example_shibuya_video PRIVATE "${ERGO_REEL_LORICA_INCLUDE_DIR}")
target_compile_options(ergo_example_shibuya_video PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
get_target_property(_pictor_binary pictor BINARY_DIR)
get_target_property(_pictor_source pictor SOURCE_DIR)
set(_reel_shaders "${_pictor_binary}/shaders")
if(TARGET pictor_sharc_shaders AND Vulkan_GLSLC_EXECUTABLE)
    set(_pictor_sharc "${_pictor_source}/shaders/sharc")
    set(_reel_shaders "${CMAKE_CURRENT_BINARY_DIR}/reel-shaders")
    set(_reel_resolve "${CMAKE_CURRENT_SOURCE_DIR}/shaders/reel_resolve.comp")
    set(_reel_shader_inputs)
    set(_reel_shader_outputs "${_reel_shaders}/sharc_resolve.comp.spv")
    foreach(_pass IN ITEMS sharc_hit.comp sharc_march.comp sharc_compact.comp sharc_update.comp
            sharc_ao_bake.comp sharc_gbuffer_resolve.comp sharc_gbuffer.vert sharc_gbuffer.frag
            sharc_shadow.vert)
        list(APPEND _reel_shader_inputs "${_pictor_binary}/shaders/${_pass}.spv")
        list(APPEND _reel_shader_outputs "${_reel_shaders}/${_pass}.spv")
    endforeach()
    add_custom_command(OUTPUT ${_reel_shader_outputs}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_reel_shaders}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_reel_shader_inputs} "${_reel_shaders}"
        COMMAND "${Vulkan_GLSLC_EXECUTABLE}" -O "-I${_pictor_sharc}" "${_reel_resolve}"
            -o "${_reel_shaders}/sharc_resolve.comp.spv"
        DEPENDS ${_reel_shader_inputs} "${_reel_resolve}" "${_pictor_sharc}/sharc_common.glsl"
            "${_pictor_sharc}/sharc_moments.glsl"
        VERBATIM)
    add_custom_target(reel_shaders DEPENDS ${_reel_shader_outputs})
    add_dependencies(reel_shaders pictor_sharc_shaders)
    add_dependencies(ergo_example_shibuya_video reel_shaders)
endif()
target_compile_definitions(ergo_example_shibuya_video PRIVATE REEL_SHADERS="${_reel_shaders}")
set(_reel_gbuffer "${_pictor_source}/demo/sharc")
if(EXISTS "${_reel_gbuffer}/gbuffer_renderer.cpp")
    target_sources(ergo_example_shibuya_video PRIVATE "${_reel_gbuffer}/gbuffer_renderer.cpp")
    target_include_directories(ergo_example_shibuya_video PRIVATE "${_reel_gbuffer}")
    target_compile_definitions(ergo_example_shibuya_video PRIVATE REEL_HAS_PICTOR_GBUFFER=1)
endif()
