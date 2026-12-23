set(construction_dir ${CMAKE_CURRENT_LIST_DIR})
set(construction_png ${construction_dir}/art/construction.png)
set(construction_embed ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_construction_atlas.cmake)
set(construction_header ${CONFIG_GENERATED_DIR}/construction_atlas_generated.hpp)
add_custom_command(OUTPUT ${construction_header}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${construction_png} -DOUTPUT=${construction_header}
            -P ${construction_embed}
    DEPENDS ${construction_embed} ${construction_png}
    VERBATIM)
add_custom_target(generate-construction-atlas DEPENDS ${construction_header})

target_sources(hyprimate-core PRIVATE
    ${construction_dir}/ConstructionSite.cpp
    ${construction_dir}/ConstructionCrew.cpp
    ${construction_dir}/studies/IntactTransport.cpp
    ${construction_dir}/studies/IntactTransportCarry.cpp
    ${construction_dir}/studies/IntactTransportCrane.cpp
    ${construction_dir}/studies/EdgeStretch.cpp
    ${construction_dir}/studies/PieceRelocation.cpp
    ${construction_dir}/studies/RegionalClose.cpp
    ${construction_dir}/studies/RegionalCloseMesh.cpp
    ${construction_dir}/ConstructionCloseSite.cpp
    ${construction_dir}/ConstructionCloseSource.cpp
    ${construction_dir}/ConstructionCloseArt.cpp
    ${construction_dir}/ConstructionMotionArt.cpp
    ${construction_dir}/ConstructionCraneArt.cpp
    ${construction_dir}/ConstructionPieceArt.cpp
    ${construction_dir}/ConstructionMotionSite.cpp)
if(TARGET clang-tidy-check)
    add_dependencies(clang-tidy-check generate-construction-atlas)
endif()

if(BUILD_TESTING)
    function(add_construction_test target test_source)
        add_executable(${target} ${construction_dir}/${test_source} ${ARGN})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(${target} PRIVATE hyprimate-core)
        add_test(NAME ${target} COMMAND ${target})
    endfunction()
    add_construction_test(construction-site-tests tests/ConstructionSiteTests.cpp)
    add_construction_test(construction-motion-art-tests tests/ConstructionMotionArtTests.cpp)
    add_construction_test(construction-transport-art-tests tests/ConstructionTransportArtTests.cpp)
    add_construction_test(construction-motion-site-tests tests/ConstructionMotionSiteTests.cpp)
    add_construction_test(construction-intact-transport-tests studies/tests/IntactTransportTests.cpp)
    add_construction_test(construction-edge-stretch-tests studies/tests/EdgeStretchTests.cpp)
    add_construction_test(construction-piece-relocation-tests studies/tests/PieceRelocationTests.cpp)
    add_construction_test(construction-regional-close-tests studies/tests/RegionalCloseTests.cpp)
    add_construction_test(construction-publication-tests tests/ConstructionPublicationTests.cpp)
    add_construction_test(construction-close-site-tests tests/ConstructionCloseSiteTests.cpp)
    add_executable(construction-material-tests
        ${construction_dir}/tests/ConstructionMaterialTests.cpp
        ${construction_dir}/ConstructionMaterial.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/gl/GlProgram.cpp)
    add_dependencies(construction-material-tests generate-construction-atlas)
    target_include_directories(construction-material-tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CONFIG_GENERATED_DIR})
    target_link_libraries(construction-material-tests PRIVATE hyprimate-core PkgConfig::TEST_EGL PNG::PNG)
    add_test(NAME construction-material-tests COMMAND construction-material-tests)
    add_test(NAME construction-material-es30-tests COMMAND construction-material-tests --require-es30)
    set_tests_properties(construction-material-tests construction-material-es30-tests
        PROPERTIES ENVIRONMENT "EGL_PLATFORM=surfaceless" SKIP_RETURN_CODE 77)
    set_property(TEST construction-material-es30-tests APPEND PROPERTY ENVIRONMENT MESA_GLES_VERSION_OVERRIDE=3.0)
    if(HYPRIMATE_ENABLE_WASM)
        add_executable(shader-construction-package-replay EXCLUDE_FROM_ALL
            ${construction_dir}/tests/ConstructionPackageReplay.cpp
            ${construction_dir}/ConstructionMaterial.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/gl/GlProgram.cpp)
        add_dependencies(shader-construction-package-replay generate-construction-atlas)
        cmake_language(DEFER CALL target_link_libraries shader-construction-package-replay PRIVATE
            shader-gles hyprimate-core PkgConfig::TEST_EGL PNG::PNG)
        target_include_directories(shader-construction-package-replay PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CONFIG_GENERATED_DIR})
    endif()
endif()
