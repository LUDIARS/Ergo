# Opt-in only, via CMAKE_PROJECT_INCLUDE in build.sh.
if(PROJECT_NAME STREQUAL "Ergo")
    enable_language(C)
    find_package(glfw3 3.4 REQUIRED)
    find_package(Vulkan REQUIRED)
    set_property(SOURCE tools/studio/plugins/git/git_plugin.cpp APPEND PROPERTY COMPILE_OPTIONS "-include" "algorithm")
    function(configure_capture_shell)
        # Pictor needs Xlib. Keep its macros out of the consuming Studio headers.
        foreach(t ergo_render ergo_studio_shell ergo_studio test_frame_composer test_studio_shell_text)
            target_compile_options(${t} PRIVATE -UVK_USE_PLATFORM_XLIB_KHR)
        endforeach()
        # Do not embed the checkout paths from diagnostics in the executable.
        function(remap_capture_diagnostic target source)
            get_target_property(root ${target} SOURCE_DIR)
            set_property(SOURCE "${root}/${source}" TARGET_DIRECTORY ${target} APPEND
                         PROPERTY COMPILE_OPTIONS "-ffile-prefix-map=${root}=${target}")
        endfunction()
        remap_capture_diagnostic(pictor src/surface/vulkan_context.cpp)
        remap_capture_diagnostic(portus src/core/crypto.cpp)
        set_target_properties(ergo_studio PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE
                              INSTALL_RPATH "$ORIGIN/lib")
    endfunction()
    cmake_language(DEFER CALL configure_capture_shell)
endif()
