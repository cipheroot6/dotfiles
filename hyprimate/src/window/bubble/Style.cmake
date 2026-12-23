set(BUBBLE_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/window/bubble/shaders)
set(BUBBLE_SHADER_EMBEDDER ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_shaders.cmake)
add_custom_command(
    OUTPUT ${CONFIG_GENERATED_DIR}/bubble_shaders_generated.hpp
    COMMAND ${CMAKE_COMMAND}
            -DSTYLE=bubble
            -DSOURCE_DIR=${BUBBLE_SHADER_DIR}
            -DOUTPUT=${CONFIG_GENERATED_DIR}/bubble_shaders_generated.hpp
            -DDEPFILE=${CONFIG_GENERATED_DIR}/bubble_shaders_generated.d
            -P ${BUBBLE_SHADER_EMBEDDER}
    DEPENDS ${BUBBLE_SHADER_EMBEDDER}
    DEPFILE ${CONFIG_GENERATED_DIR}/bubble_shaders_generated.d
    VERBATIM
)
add_custom_target(generate-bubble-shaders DEPENDS ${CONFIG_GENERATED_DIR}/bubble_shaders_generated.hpp)

target_sources(hyprimate-core PRIVATE
    src/window/bubble/Bubble.cpp
    src/window/bubble/BubbleFrame.cpp
    src/window/bubble/BubbleFoam.cpp
    src/window/bubble/BubbleFoamAccess.cpp
    src/window/bubble/BubbleFormation.cpp
    src/window/bubble/BubbleRupture.cpp
    src/window/bubble/BubbleRuptureEvents.cpp
    src/window/bubble/BubbleSheets.cpp
    src/window/bubble/BubbleDebris.cpp
    src/window/bubble/BubbleOptics.cpp
    src/window/bubble/BubbleMotion.cpp
    src/window/bubble/BubbleDeformation.cpp
    src/window/bubble/BubbleMicrobubbles.cpp
    src/window/bubble/BubbleMotionTrail.cpp
    src/window/bubble/BubbleWake.cpp
)

target_sources(hyprimate PRIVATE
    src/window/bubble/BubbleLiveStyle.cpp
    src/window/bubble/BubbleRenderer.cpp
    src/window/bubble/BubbleMaterial.cpp
    src/window/bubble/BubbleMaterialMembranes.cpp
    src/window/bubble/BubbleMaterialEffects.cpp
    src/window/bubble/BubbleVestige.cpp
    src/window/bubble/BubbleWallpaper.cpp
)

add_dependencies(hyprimate generate-bubble-shaders)
if(TARGET clang-tidy-check)
    add_dependencies(clang-tidy-check generate-bubble-shaders)
endif()

if(BUILD_TESTING)
    add_executable(bubble-tests src/window/bubble/tests/BubbleTests.cpp)
    target_link_libraries(bubble-tests PRIVATE hyprimate-core)
    target_include_directories(bubble-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME bubble-tests COMMAND bubble-tests)

    add_executable(bubble-foam-tests src/window/bubble/tests/BubbleFoamTests.cpp)
    target_link_libraries(bubble-foam-tests PRIVATE hyprimate-core)
    target_include_directories(bubble-foam-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME bubble-foam-tests COMMAND bubble-foam-tests)

    add_executable(bubble-formation-tests src/window/bubble/tests/BubbleFormationTests.cpp)
    target_link_libraries(bubble-formation-tests PRIVATE hyprimate-core)
    target_include_directories(bubble-formation-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME bubble-formation-tests COMMAND bubble-formation-tests)

    add_executable(bubble-rupture-tests src/window/bubble/tests/BubbleRuptureTests.cpp)
    target_link_libraries(bubble-rupture-tests PRIVATE hyprimate-core)
    target_include_directories(bubble-rupture-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME bubble-rupture-tests COMMAND bubble-rupture-tests)

    add_executable(bubble-optics-tests src/window/bubble/tests/BubbleOpticsTests.cpp)
    target_link_libraries(bubble-optics-tests PRIVATE hyprimate-core)
    target_include_directories(bubble-optics-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME bubble-optics-tests COMMAND bubble-optics-tests)

    add_executable(bubble-motion-tests src/window/bubble/tests/BubbleMotionTests.cpp)
    target_link_libraries(bubble-motion-tests PRIVATE hyprimate-core)
    target_include_directories(bubble-motion-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME bubble-motion-tests COMMAND bubble-motion-tests)
    add_executable(bubble-producer-tests
        src/window/bubble/tests/BubbleProducerTests.cpp
        src/window/bubble/BubblePackage.cpp)
    target_include_directories(bubble-producer-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders)
    target_link_libraries(bubble-producer-tests PRIVATE hyprimate-core)
    add_test(NAME bubble-producer-tests COMMAND bubble-producer-tests)


    pkg_check_modules(BUBBLE_TEST_PIXMAN REQUIRED IMPORTED_TARGET pixman-1)
    add_executable(bubble-vestige-tests
        src/window/bubble/tests/BubbleVestigeTests.cpp
        src/window/bubble/BubbleLiveStyle.cpp
        src/window/bubble/BubbleVestige.cpp)
    add_dependencies(bubble-vestige-tests generate-config)
    target_include_directories(bubble-vestige-tests PRIVATE ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_compile_options(bubble-vestige-tests PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(bubble-vestige-tests PRIVATE -Wl,--gc-sections)
    target_link_libraries(bubble-vestige-tests PRIVATE hyprimate-core PkgConfig::HYPRLAND PkgConfig::BUBBLE_TEST_PIXMAN)
    add_test(NAME bubble-vestige-tests COMMAND bubble-vestige-tests)

    add_executable(bubble-material-tests
        src/window/bubble/tests/BubbleMaterialTests.cpp
        src/window/bubble/BubblePackage.cpp
        src/window/bubble/BubbleMaterial.cpp
        src/window/bubble/BubbleMaterialMembranes.cpp
        src/window/bubble/BubbleMaterialEffects.cpp)
    add_dependencies(bubble-material-tests generate-bubble-shaders)
    target_include_directories(bubble-material-tests PRIVATE ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(bubble-material-tests PRIVATE hyprimate-core PkgConfig::TEST_EGL)
    add_test(NAME bubble-material-tests COMMAND bubble-material-tests)
    if(HYPRIMATE_ENABLE_WASM)
        add_executable(shader-bubble-formation-package-replay EXCLUDE_FROM_ALL
            src/window/bubble/tests/BubblePackageReplay.cpp
            src/window/bubble/BubbleMaterial.cpp
            src/window/bubble/BubbleMaterialMembranes.cpp
            src/window/bubble/BubbleMaterialEffects.cpp)
        add_dependencies(shader-bubble-formation-package-replay generate-bubble-shaders)
        target_include_directories(shader-bubble-formation-package-replay PRIVATE
            ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        # shader-gles is declared by the later shader style.
        cmake_language(DEFER CALL target_link_libraries shader-bubble-formation-package-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL)
        add_executable(shader-bubble-lifecycle-replay EXCLUDE_FROM_ALL
            src/window/bubble/tests/BubbleLifecycleReplay.cpp
            src/window/bubble/BubblePackage.cpp
            src/window/bubble/BubbleMaterial.cpp
            src/window/bubble/BubbleMaterialMembranes.cpp
            src/window/bubble/BubbleMaterialEffects.cpp)
        add_dependencies(shader-bubble-lifecycle-replay generate-bubble-shaders)
        target_include_directories(shader-bubble-lifecycle-replay PRIVATE
            ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        cmake_language(DEFER CALL target_link_libraries shader-bubble-lifecycle-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL)
        add_executable(bubble-wake-parity-tests EXCLUDE_FROM_ALL
            src/window/bubble/tests/BubbleWakeParity.cpp
            src/window/bubble/BubbleScreen.cpp
            src/window/bubble/BubbleMaterial.cpp
            src/window/bubble/BubbleMaterialMembranes.cpp
            src/window/bubble/BubbleMaterialEffects.cpp)
        add_dependencies(bubble-wake-parity-tests generate-bubble-shaders)
        target_include_directories(bubble-wake-parity-tests PRIVATE
            ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        cmake_language(DEFER CALL target_link_libraries bubble-wake-parity-tests PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL)
        add_executable(shader-bubble-screen-replay EXCLUDE_FROM_ALL
            src/window/bubble/tests/BubbleScreenReplay.cpp
            src/window/bubble/BubbleScreen.cpp)
        target_include_directories(shader-bubble-screen-replay PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders)
        cmake_language(DEFER CALL target_link_libraries shader-bubble-screen-replay PRIVATE
            shader-wasm hyprimate-core)
        add_executable(shader-bubble-fuel-probe EXCLUDE_FROM_ALL
            src/window/bubble/tests/BubbleFuelProbe.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-bubble-fuel-probe PRIVATE shader-wasm)
        if(EXISTS "${WASI_SDK_PATH}/bin/clang++" AND EXISTS "${WASI_SDK_PATH}/share/wasi-sysroot")
            # These targets back registered CTest cases, so a normal test build
            # must produce them whenever the package can be built.
            set_target_properties(shader-bubble-lifecycle-replay shader-bubble-screen-replay
                PROPERTIES EXCLUDE_FROM_ALL FALSE)
            set(bubble_package "${CMAKE_CURRENT_BINARY_DIR}/wasm-bubble")
            file(GLOB bubble_package_inputs CONFIGURE_DEPENDS
                "${CMAKE_CURRENT_SOURCE_DIR}/src/window/bubble/*.hpp"
                "${CMAKE_CURRENT_SOURCE_DIR}/src/window/bubble/*.cpp"
                "${CMAKE_CURRENT_SOURCE_DIR}/src/window/bubble/shaders/*"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/*.cpp"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/*.hpp"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/*.vert"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/*.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/*.sh"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/*.json")
            add_custom_command(
                OUTPUT "${bubble_package}/simulation.wasm" "${bubble_package}/screen-oracle.wasm"
                    "${bubble_package}/fuel-probe.wasm"
                    "${bubble_package}/effect.json" "${bubble_package}/film.rgba16f"
                    "${bubble_package}/membrane.frag" "${bubble_package}/curl.vert" "${bubble_package}/curl.frag"
                    "${bubble_package}/microbubble.vert" "${bubble_package}/microbubble.frag"
                    "${bubble_package}/particle.vert" "${bubble_package}/particle.frag"
                    "${bubble_package}/screen.vert" "${bubble_package}/screen-film.frag"
                    "${bubble_package}/screen-micro.frag" "${bubble_package}/screen-bead.frag"
                COMMAND "${CMAKE_COMMAND}" -E env "WASI_SDK_PATH=${WASI_SDK_PATH}"
                    bash "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-bubble/build.sh" "${bubble_package}"
                DEPENDS ${bubble_package_inputs}
                    examples/shaders/hyprimate_window_v1.h examples/shaders/hyprimate_wasm_v1.h
                    examples/shaders/hyprimate_continuation_v1.h examples/shaders/hyprimate_screen_layer_v1.hpp
                    examples/shaders/hyprimate_window_worker_v1.h
                    examples/shaders/wasm-cxx-no-io.cpp examples/shaders/wasm-bubble-formation/film-table.cpp
                    src/shared/Core.hpp src/shared/NumericDomain.hpp
                VERBATIM)
            add_custom_target(shader-bubble-package DEPENDS
                "${bubble_package}/simulation.wasm" "${bubble_package}/screen-oracle.wasm"
                "${bubble_package}/fuel-probe.wasm"
                "${bubble_package}/effect.json" "${bubble_package}/film.rgba16f"
                "${bubble_package}/membrane.frag" "${bubble_package}/curl.vert" "${bubble_package}/curl.frag"
                "${bubble_package}/microbubble.vert" "${bubble_package}/microbubble.frag"
                "${bubble_package}/particle.vert" "${bubble_package}/particle.frag"
                "${bubble_package}/screen.vert" "${bubble_package}/screen-film.frag"
                "${bubble_package}/screen-micro.frag" "${bubble_package}/screen-bead.frag")
            add_dependencies(shader-bubble-lifecycle-replay shader-bubble-package)
            add_dependencies(shader-bubble-screen-replay shader-bubble-package)
            add_dependencies(shader-bubble-fuel-probe shader-bubble-package)
            add_test(NAME shader-bubble-lifecycle-replay
                COMMAND shader-bubble-lifecycle-replay "${bubble_package}/effect.json")
            add_test(NAME shader-bubble-lifecycle-es30-replay
                COMMAND shader-bubble-lifecycle-replay "${bubble_package}/effect.json" --require-es30)
            set_target_properties(bubble-wake-parity-tests PROPERTIES EXCLUDE_FROM_ALL FALSE)
            add_dependencies(bubble-wake-parity-tests shader-bubble-package)
            # Visual parity is a test; the timing gate is host-load sensitive and is run by hand.
            add_test(NAME bubble-wake-parity-tests
                COMMAND bubble-wake-parity-tests "${bubble_package}/effect.json" --skip-timing)
            add_test(NAME bubble-wake-parity-es30-tests
                COMMAND bubble-wake-parity-tests "${bubble_package}/effect.json" --skip-timing --require-es30)
            set_tests_properties(bubble-wake-parity-tests bubble-wake-parity-es30-tests
                PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")
            set_property(TEST bubble-wake-parity-es30-tests APPEND PROPERTY ENVIRONMENT
                "MESA_GLES_VERSION_OVERRIDE=3.0" "LIBGL_ALWAYS_SOFTWARE=true")
            if(BUBBLE_MESA_EGL_VENDOR_JSON)
                set_property(TEST bubble-wake-parity-es30-tests APPEND PROPERTY ENVIRONMENT
                    "__EGL_VENDOR_LIBRARY_FILENAMES=${BUBBLE_MESA_EGL_VENDOR_JSON}")
            endif()
            add_test(NAME shader-bubble-screen-replay
                COMMAND shader-bubble-screen-replay "${bubble_package}/screen-oracle.wasm" "${bubble_package}/simulation.wasm")
            set_tests_properties(shader-bubble-lifecycle-replay shader-bubble-lifecycle-es30-replay
                PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")
            set_property(TEST shader-bubble-lifecycle-es30-replay APPEND PROPERTY ENVIRONMENT
                "MESA_GLES_VERSION_OVERRIDE=3.0" "LIBGL_ALWAYS_SOFTWARE=true")
            find_file(BUBBLE_MESA_EGL_VENDOR_JSON 50_mesa.json
                PATH_SUFFIXES glvnd/egl_vendor.d PATHS /usr/local/share /usr/share)
            if(BUBBLE_MESA_EGL_VENDOR_JSON)
                set_property(TEST shader-bubble-lifecycle-es30-replay APPEND PROPERTY ENVIRONMENT
                    "__EGL_VENDOR_LIBRARY_FILENAMES=${BUBBLE_MESA_EGL_VENDOR_JSON}")
            endif()
        endif()
    endif()
    set_tests_properties(bubble-material-tests PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")
endif()
