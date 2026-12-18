cmake_minimum_required(VERSION 3.16)
project(dynamic-island-config-app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

include(GNUInstallDirs)

find_package(Qt6 REQUIRED COMPONENTS
    Gui
    Qml
    Quick
    QuickControls2
    QuickDialogs2
    Test
)

qt_add_executable(dynamic-island-config-app
    main.cpp
    backend.hpp
    backend.cpp
    shortcut_utils.hpp
    shortcut_utils.cpp
    resources.qrc
)

target_link_libraries(dynamic-island-config-app PRIVATE
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QuickDialogs2
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/shortcut_config_tests.cpp")
    add_executable(dynamic_island_shortcut_config_tests
        tests/shortcut_config_tests.cpp
        backend.hpp
        backend.cpp
        shortcut_utils.hpp
        shortcut_utils.cpp
    )

    target_include_directories(dynamic_island_shortcut_config_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_link_libraries(dynamic_island_shortcut_config_tests PRIVATE
        Qt6::Gui
        Qt6::Test
    )

    add_test(NAME dynamic_island_shortcut_config COMMAND dynamic_island_shortcut_config_tests)
endif()

set_source_files_properties(Theme.qml ConfigStore.qml PROPERTIES
    QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(dynamic-island-config-app
    URI DynamicIslandConfig
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml

    QML_FILES
        Main.qml
        Theme.qml
        ConfigStore.qml
        PagePanel.qml
        ConfigTextField.qml
        HiddenPathDialog.qml
        General.qml
        CustomPage.qml
        Wallpaper.qml
        WallpaperSettings.qml
        TlpSettings.qml
        FontSettings.qml
        Interaction.qml
        Shortcut.qml
        ApplicationLauncherSettings.qml
)

install(TARGETS dynamic-island-config-app
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/DynamicIslandConfig
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/qt6/qml
    PATTERN "*.qrc" EXCLUDE
)

install(FILES dynamic-island-config.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

add_test(NAME dynamic_island_config_qml
    COMMAND dynamic-island-config-app --validate-qml
)
set_tests_properties(dynamic_island_config_qml PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
