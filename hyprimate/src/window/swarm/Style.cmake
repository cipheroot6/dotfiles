set(SWARM_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/shaders)
set(SWARM_SHADER_EMBEDDER ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_shaders.cmake)
add_custom_command(
    OUTPUT ${CONFIG_GENERATED_DIR}/swarm_shaders_generated.hpp
    COMMAND ${CMAKE_COMMAND}
            -DSTYLE=swarm
            -DSOURCE_DIR=${SWARM_SHADER_DIR}
            -DOUTPUT=${CONFIG_GENERATED_DIR}/swarm_shaders_generated.hpp
            -P ${SWARM_SHADER_EMBEDDER}
    DEPENDS ${SWARM_SHADER_DIR}/surface.vert ${SWARM_SHADER_DIR}/surface.frag
            ${SWARM_SHADER_DIR}/field.vert ${SWARM_SHADER_DIR}/field.frag
            ${SWARM_SHADER_EMBEDDER}
    VERBATIM
)
add_custom_target(generate-swarm-shaders DEPENDS ${CONFIG_GENERATED_DIR}/swarm_shaders_generated.hpp)

target_sources(hyprimate-core PRIVATE
    src/window/swarm/Swarm.cpp
    src/window/swarm/SwarmStep.cpp
    src/window/swarm/SwarmSprite.cpp
    src/window/swarm/SwarmSpriteProjection.cpp
)

target_sources(hyprimate PRIVATE
    src/window/swarm/SwarmLiveStyle.cpp
)

# Native shader programs are required only by the independent test oracle.

# At the old default directory, existing files win and missing built-ins fall
# back to embedded data. This also applies to an explicit choice of that path.
set(swarm_default_sprite_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/sprites")
set(HYPRIMATE_SPRITE_DIR "${swarm_default_sprite_dir}" CACHE PATH "Directory containing Swarm sprites")
if(HYPRIMATE_SPRITE_DIR STREQUAL swarm_default_sprite_dir)
    set(swarm_embed_builtin 1)
else()
    set(swarm_embed_builtin 0)
endif()
target_compile_definitions(hyprimate PRIVATE HYPRIMATE_SPRITE_DIR="${HYPRIMATE_SPRITE_DIR}"
    HYPRIMATE_EMBED_BUILTIN_SPRITES=${swarm_embed_builtin})
set(swarm_sprite_files
    "${swarm_default_sprite_dir}/bird.png"
    "${swarm_default_sprite_dir}/cat.png"
    "${swarm_default_sprite_dir}/spider.png")
set(swarm_sprite_source "${CONFIG_GENERATED_DIR}/swarm_sprites_generated.cpp")
set(swarm_sprite_embedder "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_swarm_sprites.cmake")
add_custom_command(OUTPUT "${swarm_sprite_source}"
    COMMAND ${CMAKE_COMMAND} "-DSOURCE_DIR=${swarm_default_sprite_dir}"
            "-DOUTPUT=${swarm_sprite_source}" -P "${swarm_sprite_embedder}"
    DEPENDS ${swarm_sprite_files} "${swarm_sprite_embedder}"
    VERBATIM)
add_custom_target(generate-swarm-sprites DEPENDS "${swarm_sprite_source}")
pkg_check_modules(SWARM_CAIRO REQUIRED IMPORTED_TARGET cairo)
add_library(swarm-sprite-assets STATIC "${swarm_sprite_source}" src/window/swarm/SwarmSpriteLoader.cpp
    src/window/swarm/SwarmAtlas.cpp)
add_dependencies(swarm-sprite-assets generate-swarm-sprites)
target_include_directories(swarm-sprite-assets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(swarm-sprite-assets PUBLIC PkgConfig::SWARM_CAIRO PRIVATE hyprimate-core)
target_link_libraries(hyprimate PRIVATE swarm-sprite-assets)
if(TARGET clang-tidy-check)
    add_dependencies(clang-tidy-check generate-swarm-sprites)
endif()

if(BUILD_TESTING)
    add_executable(swarm-tests src/window/swarm/tests/SwarmTests.cpp)
    target_link_libraries(swarm-tests PRIVATE hyprimate-core)
    target_include_directories(swarm-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME swarm-tests COMMAND swarm-tests)

    add_executable(swarm-acceptance-stats-tests src/window/swarm/tests/SwarmAcceptanceStatsTests.cpp)
    add_test(NAME swarm-acceptance-stats-tests COMMAND swarm-acceptance-stats-tests)
    add_executable(swarm-offscreen-device-tests src/window/swarm/tests/SwarmOffscreenDeviceTests.cpp)
    add_test(NAME swarm-offscreen-device-tests COMMAND swarm-offscreen-device-tests)


    # Private compositor pass using the shipped native renderer and package runtime.
    add_library(swarm-native-pass-probe SHARED EXCLUDE_FROM_ALL
        src/window/swarm/tests/SwarmNativePassProbe.cpp
        src/window/swarm/tests/NativeSwarmStyle.cpp
        src/window/swarm/SwarmRenderer.cpp
        src/window/swarm/SwarmSurface.cpp
        src/window/swarm/tests/SwarmAcceptanceFixture.cpp
        src/window/swarm/tests/SwarmHostSelectionProbe.cpp)
    set_target_properties(swarm-native-pass-probe PROPERTIES PREFIX "")
    add_dependencies(swarm-native-pass-probe generate-config generate-swarm-shaders)
    target_link_libraries(swarm-native-pass-probe PRIVATE swarm-sprite-assets)
    target_include_directories(swarm-native-pass-probe PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src ${CONFIG_GENERATED_DIR})
    cmake_language(DEFER CALL target_link_libraries swarm-native-pass-probe PRIVATE
        hyprimate hyprimate-core shader-gles PkgConfig::HYPRLAND PkgConfig::PLANET_LUA
        PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
    target_compile_definitions(swarm-native-pass-probe PRIVATE HYPRIMATE_SPRITE_DIR="${HYPRIMATE_SPRITE_DIR}"
        HYPRIMATE_EMBED_BUILTIN_SPRITES=${swarm_embed_builtin})
    target_compile_options(swarm-native-pass-probe PRIVATE
        -frtti $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
    target_link_options(swarm-native-pass-probe PRIVATE -Wl,--exclude-libs,ALL)

    add_executable(swarm-sprite-assets-tests src/window/swarm/tests/SwarmSpriteAssetsTests.cpp)
    target_link_libraries(swarm-sprite-assets-tests PRIVATE swarm-sprite-assets hyprimate-core)
    target_include_directories(swarm-sprite-assets-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_compile_definitions(swarm-sprite-assets-tests PRIVATE SWARM_TEST_SPRITE_DIR="${swarm_default_sprite_dir}")
    add_test(NAME swarm-sprite-assets-tests COMMAND swarm-sprite-assets-tests)
    if(HYPRIMATE_ENABLE_WASM)
        set(HYPRIMATE_SWARM_PROBE_WASI_SDK "$ENV{WASI_SDK_PATH}" CACHE PATH
            "WASI SDK for the optional Swarm CPU parity probes")
        if(HYPRIMATE_SWARM_PROBE_WASI_SDK)
            set(swarm_probe_guests)
            foreach(mode 0 4 2 5)
                set(guest "${CMAKE_CURRENT_BINARY_DIR}/swarm-cpu-probe-${mode}.wasm")
                add_custom_command(OUTPUT "${guest}"
                    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/src/window/swarm/tests/build-probes.sh"
                        "${HYPRIMATE_SWARM_PROBE_WASI_SDK}" "${CMAKE_CURRENT_SOURCE_DIR}" "${guest}" "${mode}"
                    DEPENDS src/window/swarm/tests/build-probes.sh src/window/swarm/tests/SwarmProbeGuest.cpp
                        src/window/swarm/tests/SwarmProbe.hpp src/window/swarm/tests/SwarmSnapshot.hpp
                        src/window/swarm/Swarm.cpp src/window/swarm/SwarmStep.cpp
                        src/window/swarm/Swarm.hpp src/window/swarm/SwarmDetail.hpp
                        examples/shaders/wasm-swarm/math.cpp examples/shaders/hyprimate_math_v1.h
                    VERBATIM)
                list(APPEND swarm_probe_guests "${guest}")
            endforeach()
            add_custom_target(swarm-cpu-probe-guests DEPENDS ${swarm_probe_guests})
            add_executable(swarm-cpu-parity src/window/swarm/tests/SwarmCpuParity.cpp)
            add_dependencies(swarm-cpu-parity swarm-cpu-probe-guests)
            cmake_language(DEFER CALL target_link_libraries swarm-cpu-parity PRIVATE shader-wasm hyprimate-core)
            target_include_directories(swarm-cpu-parity PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
            add_executable(swarm-cpu-bench EXCLUDE_FROM_ALL src/window/swarm/tests/SwarmCpuBench.cpp)
            add_dependencies(swarm-cpu-bench swarm-cpu-probe-guests)
            cmake_language(DEFER CALL target_link_libraries swarm-cpu-bench PRIVATE shader-wasm hyprimate-core)
            target_include_directories(swarm-cpu-bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/examples/shaders")
            add_test(NAME swarm-cpu-parity COMMAND swarm-cpu-parity ${swarm_probe_guests})
        endif()
        add_executable(shader-swarm-package-replay EXCLUDE_FROM_ALL
            src/window/swarm/tests/SwarmPackageReplay.cpp
            src/window/swarm/tests/SwarmAcceptanceFixture.cpp
            src/window/swarm/tests/SwarmRasterParity.cpp)
        # shader-gles and nlohmann_json are declared by the later shader style.
        cmake_language(DEFER CALL target_link_libraries shader-swarm-package-replay PRIVATE
            shader-gles hyprimate-core swarm-sprite-assets PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
        target_link_options(shader-swarm-package-replay PRIVATE
            "LINKER:--wrap=glBufferSubData" "LINKER:--wrap=glDrawArraysInstanced")
        target_compile_definitions(shader-swarm-package-replay PRIVATE
            SWARM_TEST_SPRITE_DIR="${swarm_default_sprite_dir}")
        target_include_directories(shader-swarm-package-replay PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        add_executable(swarm-raster-profile EXCLUDE_FROM_ALL
            src/window/swarm/tests/SwarmRasterProfile.cpp
            src/window/swarm/tests/SwarmAcceptanceFixture.cpp)
        cmake_language(DEFER CALL target_link_libraries swarm-raster-profile PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL nlohmann_json::nlohmann_json)
        target_include_directories(swarm-raster-profile PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    endif()
endif()
