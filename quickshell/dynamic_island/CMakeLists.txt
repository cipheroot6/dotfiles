cmake_minimum_required(VERSION 3.19)
project(DynamicIsland LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Network DBus Concurrent)

enable_testing()
add_subdirectory(config-app)

qt_add_qml_module(IslandBackend
    URI IslandBackend
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/IslandBackend
    SOURCES
        backend/SysBackend.h
        backend/SysBackend.cpp
        backend/SystemServices.h
        backend/SystemServices.cpp
        backend/CompositorBackend.h
        backend/CompositorBackend.cpp
        backend/StyleTokensBackend.h
        backend/StyleTokensBackend.cpp
        backend/FileShelfModel.h
        backend/FileShelfModel.cpp
        backend/UserConfigBackend.h
        backend/UserConfigBackend.cpp
        backend/BluetoothPairingAgent.h
        backend/BluetoothPairingAgent.cpp
        backend/WifiController.h
        backend/WifiController.cpp
        backend/WifiNetworkModel.h
        backend/WifiNetworkModel.cpp
)

target_include_directories(IslandBackend PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/backend)
target_link_libraries(IslandBackend PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Network Qt6::DBus Qt6::Concurrent udev)

find_package(Qt6 QUIET COMPONENTS Test)
find_package(Python3 COMPONENTS Interpreter QUIET)

enable_testing()

if(Qt6Test_FOUND)
    add_executable(dynamic_island_backend_tests
        tests/backend_tests.cpp
        backend/FileShelfModel.cpp
        backend/FileShelfModel.h
        backend/StyleTokensBackend.cpp
        backend/StyleTokensBackend.h
        backend/UserConfigBackend.cpp
        backend/UserConfigBackend.h
    )
    set_target_properties(dynamic_island_backend_tests PROPERTIES AUTOMOC ON)
    target_include_directories(dynamic_island_backend_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/backend")
    target_link_libraries(dynamic_island_backend_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Test)
    add_test(NAME dynamic_island_backend COMMAND dynamic_island_backend_tests)
endif()

if(Python3_Interpreter_FOUND)
    add_test(
        NAME dynamic_island_python_helpers
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -p "test_*.py" -v
    )
endif()

add_custom_target(sync-runtime
    COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SyncRuntime.cmake"
    DEPENDS IslandBackend IslandBackendplugin dynamic-island-config-app
    COMMENT "Atomically syncing IslandBackend module and dynamic-island-config-app"
    VERBATIM
)
