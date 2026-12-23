pkg_check_modules(SHADER_GLES REQUIRED IMPORTED_TARGET glesv2)

include(GNUInstallDirs)
set(HYPRIMATE_BUNDLED_SHADER_DIR "${CMAKE_INSTALL_FULL_DATADIR}/hyprimate/shaders")
set(HYPRIMATE_STAGED_SHADER_DIR "" CACHE PATH
    "Directory containing explicitly staged first-party WASM shader packages")
option(HYPRIMATE_ENABLE_WASM "Build the required ABI v1 WASM CPU runtime with Wasmtime 51" ON)
if(NOT HYPRIMATE_ENABLE_WASM)
    message(FATAL_ERROR "Production Swarm requires HYPRIMATE_ENABLE_WASM=ON; native production fallback is not available")
endif()
option(HYPRIMATE_BUILD_CLOTH_SHADERS "Build and install the opt-in Cloth WASM shader packages" OFF)
# Construction, Liquid and Paper back default backends, so every normal
# install builds them from checked-in sources. Cloth stays opt-in.
set(generated_shader_packages wasm-construction wasm-liquid wasm-paper-worker wasm-paper-resize wasm-paper-crumple)
if(HYPRIMATE_BUILD_CLOTH_SHADERS)
    list(APPEND generated_shader_packages wasm-cloth wasm-cloth-resize wasm-cloth-transition)
endif()

# Checked-in packages contain their complete runtime assets. Generated guests are
# built below unless an explicitly staged copy supplies them.
set(bundled_shader_packages
    compute-particles compute-stencil cube depth diffusion environment-emitter
    fade lava motion particles planet-hop private-blend reactive-burn
    reactive-water refraction rotation wallpaper workspace workspace-stack)
foreach(package IN LISTS bundled_shader_packages)
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/${package}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprimate/shaders"
        FILES_MATCHING PATTERN "*.json" PATTERN "*.frag" PATTERN "*.vert"
        PATTERN "*.glsl" PATTERN "*.u32le" PATTERN "*.png")
endforeach()
if(HYPRIMATE_STAGED_SHADER_DIR)
    if(NOT HYPRIMATE_ENABLE_WASM)
        message(FATAL_ERROR "HYPRIMATE_STAGED_SHADER_DIR requires HYPRIMATE_ENABLE_WASM=ON")
    endif()
    set(staged_shader_count 0)
    if(EXISTS "${HYPRIMATE_STAGED_SHADER_DIR}/wasm-swarm")
        message(FATAL_ERROR "wasm-swarm is built from the checked-in source and cannot be externally staged")
    endif()
    foreach(package wasm-burn wasm-claw wasm-cloth wasm-cloth-resize wasm-cloth-transition wasm-construction wasm-liquid
            wasm-paper-crumple wasm-paper-resize wasm-paper-worker wasm-smoke)
        set(staged "${HYPRIMATE_STAGED_SHADER_DIR}/${package}")
        if(EXISTS "${staged}")
            if(NOT EXISTS "${staged}/effect.json" OR NOT EXISTS "${staged}/simulation.wasm")
                message(FATAL_ERROR "Incomplete staged shader package: ${staged}")
            endif()
            install(DIRECTORY "${staged}" DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprimate/shaders")
            math(EXPR staged_shader_count "${staged_shader_count} + 1")
        endif()
    endforeach()
    if(staged_shader_count EQUAL 0)
        message(FATAL_ERROR "No first-party shader packages in ${HYPRIMATE_STAGED_SHADER_DIR}")
    endif()
endif()


# Package semantics and GLES execution have no Hyprland or EGL dependency.
add_library(compute-source STATIC src/compute/KernelSource.cpp)
target_include_directories(compute-source PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
add_library(compute-gles STATIC
    src/compute/Device.cpp
    src/compute/FieldStorage.cpp
    src/compute/NativeBackend.cpp
    src/compute/SlibsBackend.cpp)
target_link_libraries(compute-gles PUBLIC compute-source PkgConfig::SHADER_GLES)

add_library(shader-package STATIC src/shader/Package.cpp src/shader/PackageSelection.cpp src/shader/ShaderSource.cpp src/shader/PackageValidation.cpp)
target_include_directories(shader-package PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(shader-package PRIVATE HYPRIMATE_BUNDLED_SHADER_DIR="${HYPRIMATE_BUNDLED_SHADER_DIR}")
target_link_libraries(shader-package PRIVATE PNG::PNG nlohmann_json::nlohmann_json compute-source)
add_library(shader-gles STATIC
    src/shader/GlesRuntime.cpp
    src/shader/GlesWindowLifecycle.cpp
    src/shader/GlesState.cpp
    src/shader/GlesProgram.cpp
    src/shader/GlesInstanceStorage.cpp)
target_include_directories(shader-gles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(shader-gles PUBLIC shader-package compute-gles)
foreach(target compute-source compute-gles shader-package shader-gles)
    target_compile_options(${target} PRIVATE -frtti $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
endforeach()

option(HYPRIMATE_WORKER_RECEIPT_MARKER "Enable private worker receipt pixels for compositor evidence" OFF)
if(HYPRIMATE_WORKER_RECEIPT_MARKER)
    target_compile_definitions(hyprimate PRIVATE HYPRIMATE_WORKER_RECEIPT_MARKER=1)
    target_compile_definitions(shader-gles PRIVATE HYPRIMATE_WORKER_RECEIPT_MARKER=1)
endif()

if(HYPRIMATE_ENABLE_WASM)
    set(WASMTIME_ROOT "" CACHE PATH "Path to the Wasmtime 51 C API SDK")
    if("$ENV{WASI_SDK_PATH}" STREQUAL "" OR
        NOT EXISTS "$ENV{WASI_SDK_PATH}/bin/clang++" OR
        NOT EXISTS "$ENV{WASI_SDK_PATH}/share/wasi-sysroot")
        message(FATAL_ERROR
            "Production Swarm requires a build-time WASI SDK; set WASI_SDK_PATH to an SDK with bin/clang++ and share/wasi-sysroot")
    endif()
    find_path(WASMTIME_INCLUDE_DIR wasmtime.h HINTS "${WASMTIME_ROOT}" PATH_SUFFIXES include)
    find_library(WASMTIME_LIBRARY NAMES wasmtime HINTS "${WASMTIME_ROOT}" PATH_SUFFIXES lib)
    if(NOT WASMTIME_INCLUDE_DIR OR NOT EXISTS "${WASMTIME_INCLUDE_DIR}/wasmtime.h"
        OR NOT WASMTIME_LIBRARY OR NOT EXISTS "${WASMTIME_LIBRARY}")
        message(FATAL_ERROR "Production Swarm requires the Wasmtime 51 C API development package (wasmtime.h and shared libwasmtime.so); set WASMTIME_ROOT or install it")
    endif()

    if(NOT WASMTIME_LIBRARY MATCHES "\\.so(\\.[0-9]+)*$")
        message(FATAL_ERROR "Hyprimate requires the shared Wasmtime library to preserve trap handler lifetime")
    endif()
    file(STRINGS "${WASMTIME_INCLUDE_DIR}/wasmtime.h" WASMTIME_VERSION
        REGEX "^#define WASMTIME_VERSION_MAJOR[ \t]+51$")
    if(NOT WASMTIME_VERSION)
        message(FATAL_ERROR "Hyprimate requires the Wasmtime 51 C API SDK")
    endif()
    find_package(Threads REQUIRED)
    add_library(shader-wasm STATIC src/wasm/WasmRuntime.cpp src/wasm/WindowWorker.cpp)
    if(BUILD_TESTING AND HYPRIMATE_CONTINUATION_WITNESS)
        target_compile_definitions(shader-wasm PRIVATE HYPRIMATE_WORKER_WITNESS_HOLD=1)
    endif()
    if(HYPRIMATE_WORKER_RECEIPT_MARKER)
        target_compile_definitions(shader-wasm PRIVATE HYPRIMATE_WORKER_RECEIPT_MARKER=1)
    endif()
    target_include_directories(shader-wasm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_include_directories(shader-wasm SYSTEM PRIVATE "${WASMTIME_INCLUDE_DIR}")
    target_link_libraries(shader-wasm PRIVATE "${WASMTIME_LIBRARY}" ${CMAKE_DL_LIBS} Threads::Threads)
    target_compile_options(shader-wasm PRIVATE $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
    target_sources(shader-gles PRIVATE src/shader/GlesWasm.cpp src/shader/ContinuationConsumer.cpp)
    target_compile_definitions(shader-gles PRIVATE HYPRIMATE_ENABLE_WASM)
    target_link_libraries(shader-gles PRIVATE shader-wasm)
    # Install Wasmtime shared library into the lib directory
    install(FILES "${WASMTIME_LIBRARY}" DESTINATION "${CMAKE_INSTALL_LIBDIR}/wasmtime")
endif()
# Swarm is a complete first-party package in every normal install. Build it once
# with the configured SDK; installed users need only the packaged WASM module.
set(swarm_guest_dir "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-swarm")
set(swarm_guest_output "${CMAKE_CURRENT_BINARY_DIR}/swarm-shaders/wasm-swarm")
file(GLOB swarm_guest_shader_sources CONFIGURE_DEPENDS
    "${swarm_guest_dir}/*.vert" "${swarm_guest_dir}/*.frag")
set(swarm_guest_outputs
    "${swarm_guest_output}/effect.json"
    "${swarm_guest_output}/simulation.wasm"
    "${swarm_guest_output}/atlas.png")
foreach(shader_source IN LISTS swarm_guest_shader_sources)
    get_filename_component(shader_name "${shader_source}" NAME)
    list(APPEND swarm_guest_outputs "${swarm_guest_output}/${shader_name}")
endforeach()
file(GLOB swarm_guest_package_inputs CONFIGURE_DEPENDS
    "${swarm_guest_dir}/*.cpp" "${swarm_guest_dir}/*.sh" "${swarm_guest_dir}/*.py"
    "${swarm_guest_dir}/*.json" "${swarm_guest_dir}/*.hpp"
    "${swarm_guest_dir}/*.vert" "${swarm_guest_dir}/*.frag")
file(GLOB_RECURSE swarm_guest_headers CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shared/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shared/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/*.hpp")
add_custom_command(OUTPUT ${swarm_guest_outputs}
    COMMAND ${CMAKE_COMMAND} -E env "WASI_SDK_PATH=$ENV{WASI_SDK_PATH}"
        "HYPRIMATE_SWARM_MATH_MODE=5" bash "${swarm_guest_dir}/build.sh"
        "${swarm_guest_output}" "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/sprites/spider.png"
    DEPENDS ${swarm_guest_package_inputs} ${swarm_guest_headers}
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/sprites/spider.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-cxx-no-io.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/Swarm.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/SwarmStep.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/SwarmSpriteProjection.cpp"
    VERBATIM)
add_custom_target(wasm-swarm-package DEPENDS ${swarm_guest_outputs})
add_dependencies(hyprimate wasm-swarm-package)
install(FILES ${swarm_guest_outputs}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprimate/shaders/wasm-swarm")

# Generated first-party packages are built once with the configured SDK. An
# explicitly staged copy owns its destination; the built copy is skipped then.
file(GLOB_RECURSE generated_shader_headers CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/*.hpp")
set(generated_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/generated-shaders")
set(generated_shader_checks)
foreach(package IN LISTS generated_shader_packages)
    if(HYPRIMATE_STAGED_SHADER_DIR AND EXISTS "${HYPRIMATE_STAGED_SHADER_DIR}/${package}")
        # Default packages yield to an explicit staged override; opt-in Cloth
        # cannot be requested both ways.
        if(package MATCHES "^wasm-cloth")
            message(FATAL_ERROR "${package} is both generated by HYPRIMATE_BUILD_CLOTH_SHADERS and externally staged")
        endif()
        list(APPEND generated_shader_checks "${package}=")
        continue()
    endif()
    # Packages of one family share guest sources and shader assets.
    string(REGEX REPLACE "^(wasm-[a-z]+).*" "\\1" family "${package}")
    if(family STREQUAL "wasm-liquid")
        set(model_sources src/window/liquid/*.cpp src/window/shared/*.cpp)
        set(package_assets effect.json simulation.wasm surface-indices.u32le liquid.vert meniscus.frag surface.frag)
    elseif(family STREQUAL "wasm-cloth")
        set(model_sources src/window/cloth/*.cpp src/window/shared/*.cpp)
        set(package_assets effect.json simulation.wasm cloth.vert cloth.frag)
    elseif(family STREQUAL "wasm-construction")
        set(model_sources src/window/construction/*.cpp src/window/construction/studies/*.cpp
            src/window/construction/art/*.png)
        set(package_assets effect.json effect-close.json effect-crew-carry.json effect-resize.json
            effect-unified.json simulation.wasm atlas.png close.vert construction.vert construction.frag)
    else()
        set(model_sources src/window/paper/*.cpp src/window/shared/*.cpp)
        set(package_assets effect.json simulation.wasm paper-common.glsl paper.vert paper.frag present.frag
            shadow-depth.vert shadow-depth.frag desktop-shadow.vert desktop-shadow.frag)
        if(NOT package STREQUAL "wasm-paper-crumple")
            list(APPEND package_assets surface-indices.u32le)
        endif()
    endif()
    list(TRANSFORM model_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
    set(package_globs)
    foreach(extension cpp hpp sh py json glsl vert frag)
        list(APPEND package_globs "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/${family}*/*.${extension}")
    endforeach()
    file(GLOB package_inputs CONFIGURE_DEPENDS ${package_globs} ${model_sources})
    set(package_output "${generated_shader_dir}/${package}")
    set(package_outputs)
    foreach(asset IN LISTS package_assets)
        list(APPEND package_outputs "${package_output}/${asset}")
    endforeach()
    add_custom_command(OUTPUT ${package_outputs}
        COMMAND ${CMAKE_COMMAND} -E env "WASI_SDK_PATH=$ENV{WASI_SDK_PATH}"
            bash "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/${package}/build.sh" "${package_output}"
        DEPENDS ${package_inputs} ${generated_shader_headers}
            "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-cxx-no-io.cpp"
        VERBATIM)
    add_custom_target(${package}-package DEPENDS ${package_outputs})
    add_dependencies(hyprimate ${package}-package)
    install(FILES ${package_outputs} DESTINATION "${CMAKE_INSTALL_DATADIR}/hyprimate/shaders/${package}")
    list(APPEND generated_shader_checks "${package}=${package_output}")
endforeach()
# The installation test receives one name=build-dir argument per package
# (empty when staged); commas keep the list a single CTest argument.
string(REPLACE ";" "," generated_shader_checks "${generated_shader_checks}")


option(HYPRIMATE_SMOKE_DIAGNOSTICS "Enable intrusive Smoke qualification diagnostics" OFF)
if(HYPRIMATE_SMOKE_DIAGNOSTICS)
    if(NOT BUILD_TESTING OR NOT HYPRIMATE_ENABLE_WASM)
        message(FATAL_ERROR "HYPRIMATE_SMOKE_DIAGNOSTICS requires BUILD_TESTING and HYPRIMATE_ENABLE_WASM")
    endif()
    target_compile_definitions(shader-gles PUBLIC HYPRIMATE_SMOKE_DIAGNOSTICS=1)
endif()

option(HYPRIMATE_COMPUTE_BENCH_ADAPTER "Build the nested CPU comparator into a test-only plugin" OFF)
if(HYPRIMATE_COMPUTE_BENCH_ADAPTER)
    if(NOT BUILD_TESTING)
        message(FATAL_ERROR "HYPRIMATE_COMPUTE_BENCH_ADAPTER requires BUILD_TESTING")
    endif()
    target_sources(shader-gles PRIVATE src/compute/tests/NestedCpuAdapter.cpp)
    target_compile_definitions(shader-gles PUBLIC HYPRIMATE_COMPUTE_BENCH_ADAPTER)
    target_compile_definitions(shader-gles PRIVATE
        HYPRIMATE_SHADER_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
endif()

target_sources(hyprimate PRIVATE
    src/window/shader/ShaderLiveStyle.cpp
    src/window/shared/PackageWindowStyle.cpp
    src/shader/hyprland/WindowRenderer.cpp
    src/shader/hyprland/HyprShaderProgram.cpp
    src/shader/hyprland/HyprShaderTarget.cpp
    src/shader/hyprland/SceneShader.cpp
    src/shader/hyprland/HyprEnvironmentInteractions.cpp
    src/shader/hyprland/HyprWallpaperSource.cpp
    src/shader/hyprland/ShaderWallpaper.cpp)
target_link_libraries(hyprimate PRIVATE shader-gles)

if(BUILD_TESTING)
    add_executable(compute-example examples/compute/main.cpp)
    target_link_libraries(compute-example PRIVATE compute-gles PkgConfig::TEST_EGL)
    target_include_directories(compute-example PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME compute-example COMMAND compute-example)
    set_tests_properties(compute-example PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless")

    add_executable(compute-package-example-tests src/compute/tests/PackageExampleProof.cpp)
    target_link_libraries(compute-package-example-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
    target_include_directories(compute-package-example-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME compute-package-example-tests COMMAND compute-package-example-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
    set_tests_properties(compute-package-example-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)

    add_executable(compute-extended-state-tests src/compute/tests/ExtendedStateTests.cpp)
    target_link_libraries(compute-extended-state-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
    target_link_options(compute-extended-state-tests PRIVATE "LINKER:--wrap=glTexStorage2D")
    target_include_directories(compute-extended-state-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME compute-extended-state-tests COMMAND compute-extended-state-tests)
    set_tests_properties(compute-extended-state-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)

    add_executable(compute-tests src/compute/tests/ComputeTests.cpp)
    target_link_libraries(compute-tests PRIVATE compute-gles PkgConfig::TEST_EGL)
    target_link_options(compute-tests PRIVATE
        "LINKER:--wrap=glCreateShader"
        "LINKER:--wrap=glTexStorage2D")
    target_include_directories(compute-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME compute-tests COMMAND compute-tests)
    set_tests_properties(compute-tests PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
    add_test(NAME compute-es30-tests COMMAND compute-tests --require-es30)
    add_test(NAME compute-es31-tests COMMAND compute-tests --require-es31)
    add_test(NAME compute-es30-no-float-tests COMMAND compute-tests --require-es30 --without-float-render)
    set_tests_properties(compute-es30-tests compute-es30-no-float-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless;MESA_GLES_VERSION_OVERRIDE=3.0;LIBGL_ALWAYS_SOFTWARE=true"
        SKIP_RETURN_CODE 77)
    set_tests_properties(compute-es31-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless;MESA_GLES_VERSION_OVERRIDE=3.1;LIBGL_ALWAYS_SOFTWARE=true"
        SKIP_RETURN_CODE 77)
    set_property(TEST compute-es30-no-float-tests APPEND PROPERTY ENVIRONMENT
        "MESA_EXTENSION_OVERRIDE=-GL_EXT_color_buffer_float -GL_EXT_color_buffer_half_float")

    add_executable(compute-bench src/compute/tests/ComputeBench.cpp)
    target_link_libraries(compute-bench PRIVATE compute-gles PkgConfig::TEST_EGL)
    target_include_directories(compute-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_compile_definitions(compute-bench PRIVATE
        HYPRIMATE_SHADER_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")

    add_executable(shader-package-tests src/shader/tests/PackageTests.cpp)
    target_link_libraries(shader-package-tests PRIVATE shader-package)
    target_include_directories(shader-package-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME shader-package-tests COMMAND shader-package-tests)

    add_executable(backend-selection-tests src/shader/tests/BackendSelectionTests.cpp)
    target_link_libraries(backend-selection-tests PRIVATE shader-package)
    add_dependencies(backend-selection-tests generate-config)
    target_include_directories(backend-selection-tests PRIVATE ${CONFIG_GENERATED_DIR})
    target_compile_definitions(backend-selection-tests PRIVATE
        HYPRIMATE_SHADER_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
    add_test(NAME backend-selection-tests COMMAND backend-selection-tests)

    add_executable(shader-package-selection-tests src/shader/tests/PackageSelectionTests.cpp)
    target_link_libraries(shader-package-selection-tests PRIVATE shader-package)
    add_dependencies(shader-package-selection-tests generate-config)
    target_include_directories(shader-package-selection-tests PRIVATE ${CONFIG_GENERATED_DIR})
    add_test(NAME shader-package-installation-tests COMMAND ${CMAKE_COMMAND}
        "-Dbuild_dir=${CMAKE_CURRENT_BINARY_DIR}"
        "-Dstaging=${CMAKE_CURRENT_BINARY_DIR}/shader-install-test"
        "-Dshader_dir=${HYPRIMATE_BUNDLED_SHADER_DIR}"
        "-Dgenerated=${generated_shader_checks}"
        "-Dtest_executable=$<TARGET_FILE:shader-package-selection-tests>"
        "-Dconfig=$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/PackageInstallationTest.cmake")

    add_executable(shader-gles-tests src/shader/tests/GlesRuntimeTests.cpp)
    target_link_libraries(shader-gles-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
    target_include_directories(shader-gles-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_compile_definitions(shader-gles-tests PRIVATE
        HYPRIMATE_SHADER_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
    add_test(NAME shader-gles-tests COMMAND shader-gles-tests)
    set_tests_properties(shader-gles-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
    add_test(NAME shader-gles-es30-tests COMMAND shader-gles-tests --require-es30)
    set_tests_properties(shader-gles-es30-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless;MESA_GLES_VERSION_OVERRIDE=3.0;LIBGL_ALWAYS_SOFTWARE=true"
        SKIP_RETURN_CODE 77)
    add_executable(shader-workspace-stack-tests src/shader/tests/WorkspaceStackTests.cpp)
    target_link_libraries(shader-workspace-stack-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
    target_include_directories(shader-workspace-stack-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME shader-workspace-stack-tests COMMAND shader-workspace-stack-tests)
    set_tests_properties(shader-workspace-stack-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
    add_test(NAME shader-workspace-stack-es30-tests COMMAND shader-workspace-stack-tests --require-es30)
    set_tests_properties(shader-workspace-stack-es30-tests PROPERTIES
        ENVIRONMENT "EGL_PLATFORM=surfaceless;MESA_GLES_VERSION_OVERRIDE=3.0;LIBGL_ALWAYS_SOFTWARE=true"
        SKIP_RETURN_CODE 77)

    find_file(SHADER_MESA_EGL_VENDOR_JSON 50_mesa.json
        PATHS /usr/share/glvnd/egl_vendor.d /usr/local/share/glvnd/egl_vendor.d
        NO_DEFAULT_PATH)
    if(SHADER_MESA_EGL_VENDOR_JSON)
        set_property(TEST shader-gles-es30-tests compute-es30-tests compute-es31-tests
            compute-es30-no-float-tests shader-workspace-stack-es30-tests APPEND PROPERTY ENVIRONMENT
            "__EGL_VENDOR_LIBRARY_FILENAMES=${SHADER_MESA_EGL_VENDOR_JSON}")
    endif()

    if(HYPRIMATE_ENABLE_WASM)
        find_program(WASM_CLANG NAMES clang REQUIRED)
        find_program(WASM_LD NAMES wasm-ld REQUIRED)
        function(compile_wasm_guest output source)
            add_custom_command(OUTPUT "${output}"
                BYPRODUCTS "${output}.o"
                COMMAND "${WASM_CLANG}" --target=wasm32 -O2 -ffreestanding ${ARGN} -I "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders"
                    -MMD -MF "${output}.d" -MT "${output}" -c "${source}" -o "${output}.o"
                COMMAND "${WASM_LD}" --no-entry --export-memory "${output}.o" -o "${output}"
                DEPENDS "${source}"
                DEPFILE "${output}.d"
                VERBATIM)
        endfunction()

        set(wasm_test_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-guest.wasm")
        compile_wasm_guest("${wasm_test_guest}" "${CMAKE_CURRENT_SOURCE_DIR}/src/wasm/tests/guest.c" -msimd128)
        add_custom_target(shader-wasm-test-guest DEPENDS "${wasm_test_guest}")
        add_executable(shader-wasm-runtime-tests src/wasm/tests/RuntimeTests.cpp)
        add_dependencies(shader-wasm-runtime-tests shader-wasm-test-guest)
        target_link_libraries(shader-wasm-runtime-tests PRIVATE shader-wasm)
        target_include_directories(shader-wasm-runtime-tests PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders" "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        target_include_directories(shader-wasm-runtime-tests SYSTEM PRIVATE "${WASMTIME_INCLUDE_DIR}")
        add_test(NAME shader-wasm-runtime-tests COMMAND shader-wasm-runtime-tests "${wasm_test_guest}")

        set(math_crossing_guest "${CMAKE_CURRENT_BINARY_DIR}/math-crossing-guest.wasm")
        compile_wasm_guest("${math_crossing_guest}" "${CMAKE_CURRENT_SOURCE_DIR}/src/wasm/tests/math_crossing_guest.c"
            -D__wasi__ -msimd128)
        add_custom_target(shader-wasm-math-crossing-guest DEPENDS "${math_crossing_guest}")
        add_executable(shader-wasm-math-crossing-bench EXCLUDE_FROM_ALL src/wasm/tests/MathCrossingBench.cpp)
        add_dependencies(shader-wasm-math-crossing-bench shader-wasm-math-crossing-guest)
        target_link_libraries(shader-wasm-math-crossing-bench PRIVATE shader-wasm)

        add_executable(shader-window-worker-tests src/wasm/tests/WindowWorkerTests.cpp
            src/wasm/WindowWorker.cpp)
        target_compile_definitions(shader-window-worker-tests PRIVATE HYPRIMATE_WORKER_TEST_HOOK)
        target_link_libraries(shader-window-worker-tests PRIVATE shader-wasm)
        target_include_directories(shader-window-worker-tests SYSTEM PRIVATE "${WASMTIME_INCLUDE_DIR}")
        add_test(NAME shader-window-worker-tests COMMAND shader-window-worker-tests)

        add_executable(shader-paper-worker-comparison EXCLUDE_FROM_ALL
            src/wasm/tests/PaperWorkerComparison.cpp
            src/window/paper/PaperRenderMesh.cpp)
        target_link_libraries(shader-paper-worker-comparison PRIVATE shader-wasm hyprimate-core)

        function(stage_wasm_example name)
            set(source "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/${name}")
            set(staged "${CMAKE_CURRENT_BINARY_DIR}/${name}")
            file(MAKE_DIRECTORY "${staged}")
            foreach(asset effect.json ${ARGN})
                configure_file("${source}/${asset}" "${staged}/${asset}" COPYONLY)
            endforeach()
            compile_wasm_guest("${staged}/simulation.wasm" "${source}/simulation.c")
            add_custom_target("shader-${name}-example" DEPENDS "${staged}/simulation.wasm")
        endfunction()
        stage_wasm_example(wasm-compute signal.glsl compose.vert compose.frag)
        stage_wasm_example(wasm-mesh cards.vert cards.frag source.frag)
        stage_wasm_example(wasm-indexed geometry.vert material.frag)
        add_executable(shader-wasm-package-tests src/shader/tests/WasmPackageTests.cpp)
        add_dependencies(shader-wasm-package-tests
            shader-wasm-compute-example shader-wasm-mesh-example shader-wasm-indexed-example
            shader-wasm-test-guest)
        target_compile_definitions(shader-wasm-package-tests PRIVATE
            HYPRIMATE_WASM_TEST_GUEST="${wasm_test_guest}")
        target_link_libraries(shader-wasm-package-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
        target_link_options(shader-wasm-package-tests PRIVATE "LINKER:--wrap=glTexSubImage2D")
        target_include_directories(shader-wasm-package-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        set(wasm_compute_example "${CMAKE_CURRENT_BINARY_DIR}/wasm-compute")
        set(wasm_mesh_example "${CMAKE_CURRENT_BINARY_DIR}/wasm-mesh")
        set(wasm_index_example "${CMAKE_CURRENT_BINARY_DIR}/wasm-indexed")
        add_test(NAME shader-wasm-package-tests COMMAND shader-wasm-package-tests "${wasm_compute_example}")
        add_test(NAME shader-wasm-package-es30-tests COMMAND shader-wasm-package-tests
            "${wasm_compute_example}" --require-es30)
        add_test(NAME shader-wasm-mesh-tests COMMAND shader-wasm-package-tests --mesh "${wasm_mesh_example}")
        add_test(NAME shader-wasm-mesh-es30-tests COMMAND shader-wasm-package-tests
            --mesh "${wasm_mesh_example}" --require-es30)
        add_test(NAME shader-wasm-index-tests COMMAND shader-wasm-package-tests
            --index "${wasm_index_example}")
        add_test(NAME shader-wasm-index-es30-tests COMMAND shader-wasm-package-tests
            --index "${wasm_index_example}" --require-es30)
        set(window_lifecycle_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-window-lifecycle.wasm")
        compile_wasm_guest("${window_lifecycle_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/WindowLifecycleGuest.c")
        set(capture_lifecycle_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-capture-lifecycle.wasm")
        set(capture_large_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-capture-large.wasm")
        set(capture_unbounded_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-capture-unbounded.wasm")
        compile_wasm_guest("${capture_unbounded_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/CaptureLifecycleGuest.c")
        foreach(pair IN ITEMS "capture_lifecycle_guest;16777216" "capture_large_guest;16842752")
            list(GET pair 0 guest_variable)
            list(GET pair 1 memory_limit)
            set(output "${${guest_variable}}")
            add_custom_command(OUTPUT "${output}"
                COMMAND "${WASM_CLANG}" --target=wasm32 -O2 -ffreestanding
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders"
                    -MMD -MF "${output}.d" -MT "${output}" -c
                    "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/CaptureLifecycleGuest.c" -o "${output}.o"
                COMMAND "${WASM_LD}" --no-entry --export-memory --max-memory=${memory_limit}
                    "${output}.o" -o "${output}"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/CaptureLifecycleGuest.c"
                DEPFILE "${output}.d"
                BYPRODUCTS "${output}.o"
                VERBATIM)
        endforeach()
        set(window_worker_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-window-worker.wasm")
        compile_wasm_guest("${window_worker_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/WorkerLifecycleGuest.c")
        set(window_handoff_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-window-handoff.wasm")
        compile_wasm_guest("${window_handoff_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/WindowHandoffGuest.c")
        set(window_close_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-window-close.wasm")
        compile_wasm_guest("${window_close_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/WindowCloseGuest.c")
        add_custom_target(shader-window-lifecycle-test-guest DEPENDS
            "${window_lifecycle_guest}" "${window_worker_guest}" "${window_handoff_guest}" "${window_close_guest}"
            "${capture_lifecycle_guest}" "${capture_large_guest}" "${capture_unbounded_guest}")
        add_executable(shader-window-lifecycle-tests src/shader/tests/WindowLifecycleTests.cpp
            src/wasm/WindowWorker.cpp)
        target_compile_definitions(shader-window-lifecycle-tests PRIVATE HYPRIMATE_WORKER_TEST_HOOK)
        target_compile_definitions(shader-window-lifecycle-tests PRIVATE
            HYPRIMATE_CAPTURE_GUEST="${capture_lifecycle_guest}"
            HYPRIMATE_CAPTURE_LARGE_GUEST="${capture_large_guest}"
            HYPRIMATE_CAPTURE_UNBOUNDED_GUEST="${capture_unbounded_guest}")
        add_dependencies(shader-window-lifecycle-tests shader-window-lifecycle-test-guest)
        target_link_libraries(shader-window-lifecycle-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
        target_link_options(shader-window-lifecycle-tests PRIVATE
            "LINKER:--wrap=glBufferSubData" "LINKER:--wrap=glDrawArrays"
            "LINKER:--wrap=glDrawElements" "LINKER:--wrap=glTexStorage2D" "LINKER:--wrap=glRenderbufferStorage"
            "LINKER:--wrap=glFinish" "LINKER:--wrap=glCheckFramebufferStatus"
            "LINKER:--wrap=glBindRenderbuffer")
        target_include_directories(shader-window-lifecycle-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        add_test(NAME shader-window-lifecycle-tests COMMAND shader-window-lifecycle-tests
            "${window_lifecycle_guest}" "${window_worker_guest}" "${window_handoff_guest}" "${window_close_guest}")
        add_test(NAME shader-window-lifecycle-es30-tests COMMAND shader-window-lifecycle-tests
            "${window_lifecycle_guest}" "${window_worker_guest}" "${window_handoff_guest}" "${window_close_guest}" --require-es30)
        set(continuation_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-continuation.wasm")
        compile_wasm_guest("${continuation_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/ContinuationGuest.c")
        add_custom_target(shader-continuation-test-guest DEPENDS "${continuation_guest}")
        add_executable(shader-continuation-tests src/shader/tests/ContinuationRuntimeTests.cpp)
        add_dependencies(shader-continuation-tests shader-continuation-test-guest)
        target_link_libraries(shader-continuation-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
        target_include_directories(shader-continuation-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        add_test(NAME shader-continuation-tests COMMAND shader-continuation-tests "${continuation_guest}")
        add_test(NAME shader-continuation-es30-tests COMMAND shader-continuation-tests
            "${continuation_guest}" --require-es30)
        add_executable(shader-continuation-consumer-tests src/shader/tests/ContinuationConsumerTests.cpp)
        add_dependencies(shader-continuation-consumer-tests shader-continuation-test-guest)
        target_link_libraries(shader-continuation-consumer-tests PRIVATE shader-gles hyprimate-core PkgConfig::TEST_EGL)
        target_include_directories(shader-continuation-consumer-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        add_test(NAME shader-continuation-consumer-tests COMMAND shader-continuation-consumer-tests "${continuation_guest}")
        add_test(NAME shader-continuation-consumer-es30-tests COMMAND shader-continuation-consumer-tests
            "${continuation_guest}" --require-es30)
        set_tests_properties(shader-continuation-tests shader-continuation-es30-tests
            shader-continuation-consumer-tests shader-continuation-consumer-es30-tests PROPERTIES
            ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
        set_property(TEST shader-continuation-es30-tests shader-continuation-consumer-es30-tests APPEND PROPERTY ENVIRONMENT
            "MESA_GLES_VERSION_OVERRIDE=3.0" "LIBGL_ALWAYS_SOFTWARE=true")
        if(SHADER_MESA_EGL_VENDOR_JSON)
            set_property(TEST shader-continuation-es30-tests shader-continuation-consumer-es30-tests APPEND PROPERTY ENVIRONMENT
                "__EGL_VENDOR_LIBRARY_FILENAMES=${SHADER_MESA_EGL_VENDOR_JSON}")
        endif()
        set(window_edge_sides_guest "${CMAKE_CURRENT_BINARY_DIR}/shader-window-edge-sides.wasm")
        compile_wasm_guest("${window_edge_sides_guest}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/shader/tests/WindowEdgeSidesGuest.c")
        add_custom_target(shader-window-edge-sides-guest DEPENDS "${window_edge_sides_guest}")
        add_executable(shader-window-edge-sides-tests src/shader/tests/WindowEdgeSidesTests.cpp)
        add_dependencies(shader-window-edge-sides-tests shader-window-edge-sides-guest)
        target_link_libraries(shader-window-edge-sides-tests PRIVATE shader-gles PkgConfig::TEST_EGL)
        target_include_directories(shader-window-edge-sides-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        add_test(NAME shader-window-edge-sides-tests COMMAND shader-window-edge-sides-tests "${window_edge_sides_guest}")
        set_tests_properties(shader-window-edge-sides-tests PROPERTIES
            ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
        set_tests_properties(shader-wasm-package-tests shader-wasm-package-es30-tests
            shader-wasm-mesh-tests shader-wasm-mesh-es30-tests
            shader-wasm-index-tests shader-wasm-index-es30-tests
            shader-window-lifecycle-tests shader-window-lifecycle-es30-tests PROPERTIES
            ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
        set_property(TEST shader-wasm-package-es30-tests shader-wasm-mesh-es30-tests
            shader-wasm-index-es30-tests shader-window-lifecycle-es30-tests APPEND PROPERTY ENVIRONMENT
            "MESA_GLES_VERSION_OVERRIDE=3.0" "LIBGL_ALWAYS_SOFTWARE=true")
        if(SHADER_MESA_EGL_VENDOR_JSON)
            set_property(TEST shader-wasm-package-es30-tests shader-wasm-mesh-es30-tests
                shader-wasm-index-es30-tests shader-window-lifecycle-es30-tests APPEND PROPERTY ENVIRONMENT
                "__EGL_VENDOR_LIBRARY_FILENAMES=${SHADER_MESA_EGL_VENDOR_JSON}")
        endif()
        add_executable(shader-paper-package-material-replay EXCLUDE_FROM_ALL
            src/window/paper/tests/PaperPackageMaterialReplay.cpp
            src/window/paper/PaperMaterial.cpp
            src/window/paper/PaperRenderMesh.cpp)
        target_link_libraries(shader-paper-package-material-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL PNG::PNG)
        target_include_directories(shader-paper-package-material-replay PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        target_include_directories(shader-paper-package-material-replay SYSTEM PRIVATE "${WASMTIME_INCLUDE_DIR}")
        add_executable(shader-liquid-package-replay src/shader/tests/LiquidPackageReplay.cpp)
        target_link_libraries(shader-liquid-package-replay PRIVATE shader-gles hyprimate-core PkgConfig::TEST_EGL)
        target_include_directories(shader-liquid-package-replay PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        if(EXISTS "${WASI_SDK_PATH}/bin/clang++" AND EXISTS "${WASI_SDK_PATH}/share/wasi-sysroot")
            set(claw_package "${CMAKE_CURRENT_BINARY_DIR}/wasm-claw")
            set(claw_assets effect.json claw.glsl rest.frag shreds.vert shreds.frag)
            list(TRANSFORM claw_assets PREPEND "${claw_package}/")
            add_custom_command(OUTPUT "${claw_package}/simulation.wasm" ${claw_assets}
                COMMAND "${CMAKE_COMMAND}" -E env "WASI_SDK_PATH=${WASI_SDK_PATH}"
                    bash "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders/wasm-claw/build.sh" "${claw_package}"
                DEPENDS examples/shaders/wasm-claw/build.sh examples/shaders/wasm-claw/simulation.cpp
                    examples/shaders/wasm-claw/ClawModel.cpp examples/shaders/wasm-claw/ClawModel.hpp
                    examples/shaders/wasm-claw/effect.json examples/shaders/wasm-claw/claw.glsl
                    examples/shaders/wasm-claw/rest.frag examples/shaders/wasm-claw/shreds.vert
                    examples/shaders/wasm-claw/shreds.frag examples/shaders/hyprimate_window_v1.h
                    examples/shaders/hyprimate_wasm_v1.h examples/shaders/wasm-cxx-no-io.cpp
                VERBATIM)
            add_custom_target(shader-claw-package DEPENDS "${claw_package}/simulation.wasm" ${claw_assets})
            add_executable(shader-claw-package-replay src/shader/tests/ClawPackageReplay.cpp)
            add_dependencies(shader-claw-package-replay shader-claw-package)
            target_link_libraries(shader-claw-package-replay PRIVATE shader-gles PkgConfig::TEST_EGL)
            target_include_directories(shader-claw-package-replay PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
            add_test(NAME shader-claw-package-replay COMMAND shader-claw-package-replay "${claw_package}/effect.json")
            add_test(NAME shader-claw-package-es30-replay COMMAND shader-claw-package-replay
                "${claw_package}/effect.json" --require-es30)
            set_tests_properties(shader-claw-package-replay shader-claw-package-es30-replay PROPERTIES
                SKIP_RETURN_CODE 77 ENVIRONMENT "EGL_PLATFORM=surfaceless")
            set_property(TEST shader-claw-package-es30-replay APPEND PROPERTY ENVIRONMENT
                "MESA_GLES_VERSION_OVERRIDE=3.0" "LIBGL_ALWAYS_SOFTWARE=true")
            if(SHADER_MESA_EGL_VENDOR_JSON)
                set_property(TEST shader-claw-package-es30-replay APPEND PROPERTY ENVIRONMENT
                    "__EGL_VENDOR_LIBRARY_FILENAMES=${SHADER_MESA_EGL_VENDOR_JSON}")
            endif()
        endif()
    endif()

    add_executable(shader-runtime-bench src/shader/tests/RuntimeBench.cpp)
    target_link_libraries(shader-runtime-bench PRIVATE shader-gles PkgConfig::TEST_EGL)
    target_include_directories(shader-runtime-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_compile_definitions(shader-runtime-bench PRIVATE
        HYPRIMATE_SHADER_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
endif()
