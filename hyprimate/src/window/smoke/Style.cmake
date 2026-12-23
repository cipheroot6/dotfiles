set(SMOKE_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/window/smoke/shaders)
set(SMOKE_SHADER_EMBEDDER ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_shaders.cmake)
add_custom_command(
    OUTPUT ${CONFIG_GENERATED_DIR}/smoke_shaders_generated.hpp
    COMMAND ${CMAKE_COMMAND}
            -DSTYLE=smoke
            -DSOURCE_DIR=${SMOKE_SHADER_DIR}
            -DOUTPUT=${CONFIG_GENERATED_DIR}/smoke_shaders_generated.hpp
            -DDEPFILE=${CONFIG_GENERATED_DIR}/smoke_shaders_generated.d
            -P ${SMOKE_SHADER_EMBEDDER}
    DEPENDS ${SMOKE_SHADER_EMBEDDER}
    DEPFILE ${CONFIG_GENERATED_DIR}/smoke_shaders_generated.d
    VERBATIM
)
add_custom_target(generate-smoke-shaders DEPENDS ${CONFIG_GENERATED_DIR}/smoke_shaders_generated.hpp)

target_sources(hyprimate-core PRIVATE
    src/window/smoke/Smoke.cpp
    src/window/smoke/SmokeTransit.cpp
)

target_sources(hyprimate PRIVATE
    src/window/smoke/SmokeLiveStyle.cpp
    src/window/smoke/SmokeRenderer.cpp
    src/window/smoke/SmokeMaterial.cpp
)

add_dependencies(hyprimate generate-smoke-shaders)
if(TARGET clang-tidy-check)
    add_dependencies(clang-tidy-check generate-smoke-shaders)
endif()

if(BUILD_TESTING)
    add_executable(smoke-tests src/window/smoke/tests/SmokeTests.cpp)
    target_link_libraries(smoke-tests PRIVATE hyprimate-core)
    target_include_directories(smoke-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME smoke-tests COMMAND smoke-tests)

    add_executable(smoke-material-tests
        src/window/smoke/tests/SmokeMaterialTests.cpp
        src/window/smoke/SmokeMaterial.cpp)
    add_dependencies(smoke-material-tests generate-smoke-shaders)
    target_include_directories(smoke-material-tests PRIVATE ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(smoke-material-tests PRIVATE hyprimate-core PkgConfig::TEST_EGL)
    foreach(call glGenTextures glDeleteTextures glGenFramebuffers glDeleteFramebuffers glFramebufferTexture2D glDrawArrays)
        target_link_options(smoke-material-tests PRIVATE "LINKER:--wrap=${call}")
    endforeach()
    add_test(NAME smoke-material-tests COMMAND smoke-material-tests)
    set_tests_properties(smoke-material-tests PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")
    if(HYPRIMATE_ENABLE_WASM)
        add_executable(smoke-visual-qualification EXCLUDE_FROM_ALL
            src/window/smoke/tests/SmokeVisualQualification.cpp
            src/window/smoke/SmokeMaterial.cpp)
        add_dependencies(smoke-visual-qualification generate-config generate-smoke-shaders)
        target_include_directories(smoke-visual-qualification PRIVATE
            ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(smoke-visual-qualification PRIVATE
            hyprimate-core PkgConfig::TEST_EGL gl-allocation-fault shader-gles shader-wasm)
        foreach(call glGenTextures glDeleteTextures glGenFramebuffers glDeleteFramebuffers
                glFramebufferTexture2D glDrawArrays)
            target_link_options(smoke-visual-qualification PRIVATE "LINKER:--wrap=${call}")
        endforeach()
    endif()


    if(HYPRIMATE_ENABLE_WASM)
        add_executable(smoke-package-replay
            src/window/smoke/tests/SmokeMaterialTests.cpp
            src/window/smoke/SmokeMaterial.cpp)
        add_dependencies(smoke-package-replay generate-smoke-shaders)
        target_include_directories(smoke-package-replay PRIVATE ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_compile_definitions(smoke-package-replay PRIVATE HYPRIMATE_SMOKE_PACKAGE_REPLAY=1)
        target_link_libraries(smoke-package-replay PRIVATE hyprimate-core PkgConfig::TEST_EGL gl-allocation-fault shader-gles)
        foreach(call glGenTextures glDeleteTextures glGenFramebuffers glDeleteFramebuffers glFramebufferTexture2D glDrawArrays)
            target_link_options(smoke-package-replay PRIVATE "LINKER:--wrap=${call}")
        endforeach()
    endif()
endif()
