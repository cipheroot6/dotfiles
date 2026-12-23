add_library(cube-material STATIC src/workspace/cube/CubeMaterial.cpp src/workspace/cube/CubeMesh.cpp)
target_include_directories(cube-material PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
pkg_check_modules(CUBE_GLES REQUIRED IMPORTED_TARGET glesv2)
# The material library calls GLES directly, including outside the plugin.
target_link_libraries(cube-material PUBLIC PkgConfig::CUBE_GLES)
target_compile_options(cube-material PRIVATE -frtti $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
target_sources(hyprimate PRIVATE src/workspace/cube/CubeRenderer.cpp)
target_link_libraries(hyprimate PRIVATE cube-material)

if(BUILD_TESTING)
    add_executable(cube-renderer-tests src/workspace/cube/tests/CubeRendererTests.cpp)
    target_include_directories(cube-renderer-tests PRIVATE tests tools/cube-preview)
    target_link_libraries(cube-renderer-tests PRIVATE cube-material hyprimate-core PkgConfig::TEST_EGL)
    add_test(NAME cube-renderer-tests COMMAND cube-renderer-tests)
    set_tests_properties(cube-renderer-tests PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)

    add_executable(cube-package-tests src/workspace/cube/tests/CubePackageTests.cpp)
    target_include_directories(cube-package-tests PRIVATE tests tools/cube-preview)
    target_link_libraries(cube-package-tests PRIVATE cube-material shader-gles PkgConfig::TEST_EGL)
    set(CUBE_PACKAGE "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/cube/effect.json")
    add_test(NAME cube-package-tests COMMAND cube-package-tests "${CUBE_PACKAGE}")
    set_tests_properties(cube-package-tests PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
    add_test(NAME cube-package-es30-tests COMMAND cube-package-tests "${CUBE_PACKAGE}" --require-es30)
    set_tests_properties(cube-package-es30-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless;MESA_GLES_VERSION_OVERRIDE=3.0;LIBGL_ALWAYS_SOFTWARE=true"
        SKIP_RETURN_CODE 77)
    if(SHADER_MESA_EGL_VENDOR_JSON)
        set_property(TEST cube-package-es30-tests APPEND PROPERTY ENVIRONMENT
            "__EGL_VENDOR_LIBRARY_FILENAMES=${SHADER_MESA_EGL_VENDOR_JSON}")
    endif()

    # The film driver links the same material as the compositor; not installed with the plugin.
    add_executable(cube-production-driver EXCLUDE_FROM_ALL tools/cube-preview/production_driver.cpp)
    target_include_directories(cube-production-driver PRIVATE tests tools/cube-preview)
    target_link_libraries(cube-production-driver PRIVATE cube-material PkgConfig::TEST_EGL)
endif()
