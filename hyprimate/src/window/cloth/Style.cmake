target_sources(hyprimate-core PRIVATE
    src/window/cloth/ClothFlutter.cpp
    src/window/cloth/ClothWorkers.cpp
    src/window/cloth/ClothMovementStep.cpp
    src/window/cloth/ClothTransitionStep.cpp
    src/window/cloth/ClothRecording.cpp
    src/window/cloth/ClothPlayback.cpp
    src/window/cloth/ClothSimulation.cpp
    src/window/cloth/ClothSolver.cpp
)

target_sources(hyprimate PRIVATE
    src/window/cloth/ClothLiveStyle.cpp
)

set_source_files_properties(
    src/window/cloth/ClothFlutter.cpp
    src/window/cloth/ClothWorkers.cpp
    src/window/cloth/ClothMovementStep.cpp
    src/window/cloth/ClothTransitionStep.cpp
    src/window/cloth/ClothRecording.cpp
    src/window/cloth/ClothPlayback.cpp
    src/window/cloth/ClothSimulation.cpp
    src/window/cloth/ClothSolver.cpp
    PROPERTIES COMPILE_OPTIONS "-fvisibility=hidden;-fvisibility-inlines-hidden;-ffp-contract=off")
# The solver consumes IEEE square-root results, not libm errno. Keep contraction disabled.
set_property(SOURCE src/window/cloth/ClothSolver.cpp APPEND PROPERTY COMPILE_OPTIONS -fno-math-errno)

find_package(Threads REQUIRED)
target_link_libraries(hyprimate-core PRIVATE Threads::Threads)
if(BUILD_TESTING)
    add_executable(cloth-flutter-tests src/window/cloth/tests/ClothFlutterTests.cpp)
    target_link_libraries(cloth-flutter-tests PRIVATE hyprimate-core Threads::Threads)
    target_include_directories(cloth-flutter-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME cloth-flutter-tests COMMAND cloth-flutter-tests)

    add_executable(cloth-lease-failure-tests src/window/cloth/tests/ClothLeaseFailureTests.cpp)
    target_link_libraries(cloth-lease-failure-tests PRIVATE hyprimate-core Threads::Threads ${CMAKE_DL_LIBS})
    target_link_options(cloth-lease-failure-tests PRIVATE "-Wl,--wrap=pthread_mutex_lock")
    add_test(NAME cloth-lease-failure-tests COMMAND cloth-lease-failure-tests)

    add_executable(cloth-style-tests src/window/cloth/tests/ClothStyleTests.cpp)
    add_dependencies(cloth-style-tests generate-config)
    target_include_directories(cloth-style-tests PRIVATE
        ${CONFIG_GENERATED_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(cloth-style-tests PRIVATE hyprimate-core Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME cloth-style-tests COMMAND cloth-style-tests)

    add_executable(cloth-solver-tests src/window/cloth/tests/ClothSolverTests.cpp)
    target_link_libraries(cloth-solver-tests PRIVATE hyprimate-core)
    target_include_directories(cloth-solver-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME cloth-solver-tests COMMAND cloth-solver-tests)

    add_executable(cloth-handoff-tests src/window/cloth/tests/ClothHandoffTests.cpp)
    target_link_libraries(cloth-handoff-tests PRIVATE hyprimate-core)
    target_include_directories(cloth-handoff-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME cloth-handoff-tests COMMAND cloth-handoff-tests)

    add_executable(cloth-replay EXCLUDE_FROM_ALL src/window/cloth/tests/ClothReplay.cpp)
    if(HYPRIMATE_ENABLE_WASM)
        add_executable(shader-cloth-package-replay EXCLUDE_FROM_ALL
            src/window/cloth/tests/ClothPackageReplay.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-cloth-package-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
        target_link_options(shader-cloth-package-replay PRIVATE "LINKER:--wrap=glBufferSubData")
        target_include_directories(shader-cloth-package-replay PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        add_executable(shader-cloth-transition-replay EXCLUDE_FROM_ALL
            src/window/cloth/tests/ClothTransitionPackageReplay.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-cloth-transition-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
        target_link_options(shader-cloth-transition-replay PRIVATE "LINKER:--wrap=glBufferSubData")
        target_include_directories(shader-cloth-transition-replay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        add_executable(shader-cloth-transition-fuel EXCLUDE_FROM_ALL
            src/window/cloth/tests/ClothTransitionFuel.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-cloth-transition-fuel PRIVATE
            shader-wasm hyprimate-core)
        target_include_directories(shader-cloth-transition-fuel PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        add_executable(shader-cloth-resize-fuel EXCLUDE_FROM_ALL
            src/window/cloth/tests/ClothResizeFuel.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-cloth-resize-fuel PRIVATE shader-wasm)
        add_executable(shader-cloth-resize-replay EXCLUDE_FROM_ALL
            src/window/cloth/tests/ClothResizeReplay.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-cloth-resize-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
        target_link_options(shader-cloth-resize-replay PRIVATE "LINKER:--wrap=glBufferSubData")
        target_include_directories(shader-cloth-resize-replay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        add_executable(shader-cloth-fault-tests EXCLUDE_FROM_ALL
            src/window/cloth/tests/ClothFaultTests.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-cloth-fault-tests PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
        target_link_options(shader-cloth-fault-tests PRIVATE "LINKER:--wrap=glBufferSubData")
        target_include_directories(shader-cloth-fault-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        if(HYPRIMATE_BUILD_CLOTH_SHADERS)
            add_dependencies(shader-cloth-package-replay shader-cloth-resize-replay
                shader-cloth-fault-tests wasm-cloth-package wasm-cloth-resize-package)
            find_file(CLOTH_MESA_EGL_VENDOR_JSON 50_mesa.json
                PATHS /usr/share/glvnd/egl_vendor.d /usr/local/share/glvnd/egl_vendor.d
                NO_DEFAULT_PATH)
            set(cloth_move_manifest "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders/wasm-cloth/effect.json")
            set(cloth_resize_manifest "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders/wasm-cloth-resize/effect.json")
            add_test(NAME shader-cloth-move-replay-tests
                COMMAND shader-cloth-package-replay "${cloth_move_manifest}")
            add_test(NAME shader-cloth-move-replay-es30-tests
                COMMAND shader-cloth-package-replay "${cloth_move_manifest}" --require-es30)
            add_test(NAME shader-cloth-resize-replay-tests
                COMMAND shader-cloth-resize-replay "${cloth_resize_manifest}")
            add_test(NAME shader-cloth-resize-replay-es30-tests
                COMMAND shader-cloth-resize-replay "${cloth_resize_manifest}" --require-es30)
            add_test(NAME shader-cloth-fault-tests
                COMMAND shader-cloth-fault-tests
                    "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders/wasm-cloth"
                    "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders/wasm-cloth-resize")
            add_test(NAME shader-cloth-fault-es30-tests
                COMMAND shader-cloth-fault-tests
                    "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders/wasm-cloth"
                    "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders/wasm-cloth-resize" --require-es30)
            set_tests_properties(shader-cloth-move-replay-tests shader-cloth-resize-replay-tests
                shader-cloth-fault-tests PROPERTIES
                ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
            set_tests_properties(shader-cloth-move-replay-es30-tests
                shader-cloth-resize-replay-es30-tests shader-cloth-fault-es30-tests PROPERTIES
                ENVIRONMENT "EGL_PLATFORM=surfaceless;MESA_GLES_VERSION_OVERRIDE=3.0;LIBGL_ALWAYS_SOFTWARE=true"
                SKIP_RETURN_CODE 77)
            if(CLOTH_MESA_EGL_VENDOR_JSON)
                set_property(TEST shader-cloth-move-replay-es30-tests
                    shader-cloth-resize-replay-es30-tests shader-cloth-fault-es30-tests
                    APPEND PROPERTY ENVIRONMENT
                    "__EGL_VENDOR_LIBRARY_FILENAMES=${CLOTH_MESA_EGL_VENDOR_JSON}")
            endif()
        endif()
    endif()
    target_link_libraries(cloth-replay PRIVATE hyprimate-core)
endif()
