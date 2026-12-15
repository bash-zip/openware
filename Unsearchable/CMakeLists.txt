cmake_minimum_required(VERSION 3.16)

project(OpenWareUnsearchable VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Sql)

add_executable(OpenWareUnsearchable
    src/main.cpp
    src/mainwindow.cpp
    src/settingsdialog.cpp
    src/indexer.cpp
    src/fswatcher.cpp
    src/database.cpp
    src/entry.cpp
    include/mainwindow.h
    include/settingsdialog.h
    include/indexer.h
    include/fswatcher.h
    include/database.h
    include/entry.h
    resources/unsearchable.qrc)

target_include_directories(OpenWareUnsearchable PRIVATE include)
target_link_libraries(OpenWareUnsearchable PRIVATE Qt6::Widgets Qt6::Sql)

set_target_properties(OpenWareUnsearchable PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

include(GNUInstallDirs)
install(TARGETS OpenWareUnsearchable RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.Unsearchable.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.Unsearchable.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.Unsearchable.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
