target_sources(hyprimate-core PRIVATE
    src/window/paper/PaperCrumple.cpp
    src/window/paper/PaperInteraction.cpp
    src/window/paper/PaperTopology.cpp
    src/window/paper/PaperContact.cpp
    src/window/paper/PaperWorkers.cpp
)
find_package(Threads REQUIRED)
target_link_libraries(hyprimate-core PRIVATE Threads::Threads)

target_sources(hyprimate PRIVATE
    src/window/paper/PaperLiveStyle.cpp
    src/window/paper/PaperDraw.cpp
    src/window/paper/PaperRenderer.cpp
    src/window/paper/PaperMaterial.cpp
    src/window/paper/PaperRenderMesh.cpp
)

if(BUILD_TESTING)
    add_executable(paper-crumple-tests src/window/paper/tests/PaperCrumpleTests.cpp)
    target_link_libraries(paper-crumple-tests PRIVATE hyprimate-core)
    target_include_directories(paper-crumple-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME paper-crumple-tests COMMAND paper-crumple-tests)

    add_executable(paper-packing-tests src/window/paper/tests/PaperPackingTests.cpp)
    target_link_libraries(paper-packing-tests PRIVATE hyprimate-core)
    target_include_directories(paper-packing-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME paper-packing-tests COMMAND paper-packing-tests)

    add_executable(paper-workers-tests src/window/paper/tests/PaperWorkersTests.cpp)
    target_link_libraries(paper-workers-tests PRIVATE hyprimate-core ${CMAKE_DL_LIBS})
    target_include_directories(paper-workers-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME paper-workers-tests COMMAND paper-workers-tests)
    set_tests_properties(paper-workers-tests PROPERTIES TIMEOUT 45)

    foreach(kind IN ITEMS Topology Contact Interaction)
        string(TOLOWER "${kind}" target)
        add_executable(paper-${target}-tests src/window/paper/tests/Paper${kind}Tests.cpp)
        target_link_libraries(paper-${target}-tests PRIVATE hyprimate-core)
        target_include_directories(paper-${target}-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        add_test(NAME paper-${target}-tests COMMAND paper-${target}-tests)
    endforeach()

    add_executable(paper-material-tests tests/PaperMaterialTests.cpp
        src/window/paper/PaperMaterial.cpp
        src/window/paper/PaperRenderMesh.cpp)
    target_link_libraries(paper-material-tests PRIVATE hyprimate-core PkgConfig::TEST_EGL)
    target_include_directories(paper-material-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/dev/bench)
    add_test(NAME paper-material-tests COMMAND paper-material-tests)
    set_tests_properties(paper-material-tests PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")

    add_executable(paper-render-mesh-failure-tests
        src/window/paper/tests/PaperRenderMeshFailureTests.cpp
        src/window/paper/PaperRenderMesh.cpp)
    target_link_libraries(paper-render-mesh-failure-tests PRIVATE hyprimate-core)
    target_include_directories(paper-render-mesh-failure-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME paper-render-mesh-failure-tests COMMAND paper-render-mesh-failure-tests)

    add_executable(paper-style-tests
        src/window/paper/tests/PaperStyleTests.cpp
        src/window/paper/PaperLiveStyle.cpp)
    add_dependencies(paper-style-tests generate-config)
    target_link_libraries(paper-style-tests PRIVATE hyprimate-core)
    target_include_directories(paper-style-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CONFIG_GENERATED_DIR})
    add_test(NAME paper-style-tests COMMAND paper-style-tests)
    if(HYPRIMATE_ENABLE_WASM)
        option(HYPRIMATE_PAPER_OPEN_REPLAY "Enable the real Paper Open offscreen replay" OFF)
        set(WASI_SDK_PATH "$ENV{WASI_SDK_PATH}" CACHE PATH "WASI SDK for the paper model replay")
        if(HYPRIMATE_PAPER_OPEN_REPLAY AND
           (NOT EXISTS "${WASI_SDK_PATH}/bin/clang++" OR
            NOT EXISTS "${WASI_SDK_PATH}/share/wasi-sysroot"))
            message(FATAL_ERROR "Paper Open replay requires WASI_SDK_PATH")
        endif()
        if(EXISTS "${WASI_SDK_PATH}/bin/clang++" AND
           EXISTS "${WASI_SDK_PATH}/share/wasi-sysroot")
            set(paper_crumple_wasi "${CMAKE_CURRENT_BINARY_DIR}/paper-crumple-wasi/model.wasm")
            add_custom_command(OUTPUT "${paper_crumple_wasi}"
                COMMAND "${CMAKE_COMMAND}" -E env "WASI_SDK_PATH=${WASI_SDK_PATH}"
                    bash "${CMAKE_CURRENT_SOURCE_DIR}/src/window/paper/tests/build-crumple-wasi.sh"
                    "${paper_crumple_wasi}"
                DEPENDS
                    src/window/paper/tests/build-crumple-wasi.sh
                    src/window/paper/tests/PaperCrumpleWasiGuest.cpp
                    src/window/paper/tests/PaperCrumpleWasiFixture.hpp
                    src/window/paper/PaperCrumple.cpp src/window/paper/PaperCrumple.hpp
                    src/window/paper/PaperTopology.cpp src/window/paper/PaperTopology.hpp
                    src/window/paper/PaperMath.hpp examples/shaders/hyprimate_math_v1.h
                    src/window/paper/PaperContact.cpp src/window/paper/PaperContact.hpp
                    src/window/paper/PaperInteraction.cpp src/window/paper/PaperInteraction.hpp
                    src/window/paper/PaperSurface.hpp src/shared/Core.hpp
                    examples/shaders/hyprimate_window_v1.h examples/shaders/hyprimate_wasm_v1.h
                    examples/shaders/wasm-cxx-no-io.cpp
                VERBATIM)
            add_custom_target(paper-crumple-wasi-guest DEPENDS "${paper_crumple_wasi}")
            add_executable(paper-crumple-wasi-replay src/window/paper/tests/PaperCrumpleWasiReplay.cpp)
            add_dependencies(paper-crumple-wasi-replay paper-crumple-wasi-guest)
            cmake_language(DEFER CALL target_link_libraries paper-crumple-wasi-replay PRIVATE
                shader-wasm hyprimate-core)
            target_include_directories(paper-crumple-wasi-replay PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
            add_test(NAME paper-crumple-wasi-replay
                COMMAND paper-crumple-wasi-replay "${paper_crumple_wasi}")

        endif()
        if(HYPRIMATE_PAPER_OPEN_REPLAY)
            # The example and its shaders form an isolated, real worker package.
            set(paper_open_package "${CMAKE_CURRENT_BINARY_DIR}/paper-open-package")
            add_custom_command(
                OUTPUT "${paper_open_package}/simulation.wasm" "${paper_open_package}/effect.json"
                COMMAND "${CMAKE_COMMAND}" -E env "WASI_SDK_PATH=${WASI_SDK_PATH}"
                    bash "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-paper-crumple/build.sh"
                    "${paper_open_package}"
                DEPENDS
                    examples/shaders/wasm-paper-crumple/build.sh
                    examples/shaders/wasm-paper-crumple/simulation.cpp
                    examples/shaders/wasm-paper-crumple/effect.json
                    examples/shaders/wasm-paper-crumple/paper-common.glsl
                    examples/shaders/wasm-paper-crumple/paper.vert
                    examples/shaders/wasm-paper-crumple/shadow-depth.vert
                    examples/shaders/wasm-paper-crumple/desktop-shadow.vert
                    examples/shaders/wasm-paper-worker/paper.frag
                    examples/shaders/wasm-paper-worker/shadow-depth.frag
                    examples/shaders/wasm-paper-worker/desktop-shadow.frag
                    examples/shaders/wasm-paper-worker/present.frag
                    examples/shaders/hyprimate_window_worker_v1.h examples/shaders/hyprimate_window_worker_v3.h
                    examples/shaders/hyprimate_window_v1.h examples/shaders/hyprimate_wasm_v1.h
                    examples/shaders/wasm-cxx-no-io.cpp
                    src/window/paper/PaperCrumple.cpp src/window/paper/PaperCrumple.hpp
                    src/window/paper/PaperTopology.cpp src/window/paper/PaperTopology.hpp
                    src/window/paper/PaperMath.hpp examples/shaders/hyprimate_math_v1.h
                    src/window/paper/PaperContact.cpp src/window/paper/PaperContact.hpp
                    src/window/paper/PaperInteraction.cpp src/window/paper/PaperInteraction.hpp
                    src/window/paper/PaperInteractionHandoff.hpp
                    src/window/paper/PaperRenderMesh.cpp src/window/paper/PaperRenderMesh.hpp
                    src/window/paper/PaperRenderMeshMath.hpp src/window/paper/PaperBounds.hpp
                    src/window/paper/PaperBounds.cpp
                    src/window/paper/PaperSurface.hpp src/shared/Core.hpp
                VERBATIM)
            add_custom_target(paper-open-package-guest DEPENDS
                "${paper_open_package}/simulation.wasm" "${paper_open_package}/effect.json")
            add_executable(paper-open-package-replay
                src/window/paper/tests/PaperOpenPackageReplay.cpp
                src/window/paper/PaperMaterial.cpp src/window/paper/PaperRenderMesh.cpp)
            add_dependencies(paper-open-package-replay paper-open-package-guest)
            cmake_language(DEFER CALL target_link_libraries paper-open-package-replay PRIVATE
                shader-gles shader-wasm hyprimate-core PkgConfig::TEST_EGL)
            target_include_directories(paper-open-package-replay PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/tests")
            add_executable(paper-close-pacing-replay src/window/paper/tests/PaperClosePacingReplay.cpp)
            add_dependencies(paper-close-pacing-replay paper-open-package-guest)
            cmake_language(DEFER CALL target_link_libraries paper-close-pacing-replay PRIVATE
                shader-gles shader-wasm hyprimate-core PkgConfig::TEST_EGL)
            target_include_directories(paper-close-pacing-replay PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/tests")
            add_executable(paper-close-cost src/window/paper/tests/PaperCloseCost.cpp
                src/window/paper/PaperCrumple.cpp src/window/paper/PaperRenderMesh.cpp)
            target_compile_definitions(paper-close-cost PRIVATE HYPRIMATE_PAPER_COMPACT_CLOSE_CONTACT)
            add_dependencies(paper-close-cost paper-open-package-guest)
            cmake_language(DEFER CALL target_link_libraries paper-close-cost PRIVATE
                shader-gles shader-wasm hyprimate-core)
            add_test(NAME paper-open-package-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json")
            add_test(NAME paper-large-open-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --large-open-probe)
            set_tests_properties(paper-large-open-replay PROPERTIES TIMEOUT 120 LABELS "opt-in;paper-open")
            add_test(NAME paper-fresh-close-seeded-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --fresh-close-probe 444 304 5000 627572290321419751)
            set_tests_properties(paper-fresh-close-seeded-replay PROPERTIES TIMEOUT 120 LABELS "opt-in;paper-close")
            add_test(NAME paper-open-package-es30-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --require-es30)
            add_test(NAME paper-open-best-effort-close-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --best-effort-close)
            add_test(NAME paper-open-best-effort-close-es30-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --best-effort-close --require-es30)
            add_test(NAME paper-concurrent-close-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --concurrent-close)
            add_test(NAME paper-concurrent-close-es30-replay COMMAND paper-open-package-replay
                "${paper_open_package}/effect.json" --concurrent-close --require-es30)
            set_tests_properties(paper-concurrent-close-replay paper-concurrent-close-es30-replay PROPERTIES
                TIMEOUT 90 SKIP_RETURN_CODE 77 LABELS "opt-in;paper-close"
                ENVIRONMENT "EGL_PLATFORM=surfaceless;LP_NUM_THREADS=2")
            set_tests_properties(paper-open-package-replay paper-open-package-es30-replay PROPERTIES
                TIMEOUT 1200 SKIP_RETURN_CODE 77 LABELS "opt-in;paper-open"
                ENVIRONMENT "EGL_PLATFORM=surfaceless")
            set_tests_properties(paper-open-best-effort-close-replay
                paper-open-best-effort-close-es30-replay PROPERTIES
                TIMEOUT 90 SKIP_RETURN_CODE 77 LABELS "opt-in;paper-open;paper-close"
                ENVIRONMENT "EGL_PLATFORM=surfaceless;LP_NUM_THREADS=2")
            set_property(TEST paper-open-package-es30-replay paper-concurrent-close-es30-replay
                paper-open-best-effort-close-es30-replay APPEND PROPERTY ENVIRONMENT
                "MESA_GLES_VERSION_OVERRIDE=3.0;LIBGL_ALWAYS_SOFTWARE=true")
            if(SHADER_MESA_EGL_VENDOR_JSON)
                set_property(TEST paper-open-package-es30-replay paper-concurrent-close-es30-replay
                    paper-open-best-effort-close-es30-replay APPEND PROPERTY ENVIRONMENT
                    "__EGL_VENDOR_LIBRARY_FILENAMES=${SHADER_MESA_EGL_VENDOR_JSON}")
            endif()
        endif()
        add_executable(shader-paper-resize-package-replay EXCLUDE_FROM_ALL
            src/window/paper/tests/PaperResizePackageReplay.cpp
            src/window/paper/PaperMaterial.cpp
            src/window/paper/PaperRenderMesh.cpp)
        cmake_language(DEFER CALL target_link_libraries shader-paper-resize-package-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL)
        target_include_directories(shader-paper-resize-package-replay PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    endif()
endif()
