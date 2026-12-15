cmake_minimum_required(VERSION 3.16)

project(OpenWareDirectStats VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(OpenWareDirectStats
    src/main.cpp
    src/mainwindow.cpp
    src/scanner.cpp
    src/treemap.cpp
    src/extensionpanel.cpp
    src/nodes.cpp
    include/mainwindow.h
    include/scanner.h
    include/treemap.h
    include/extensionpanel.h
    include/nodes.h
    resources/directstats.qrc)

target_include_directories(OpenWareDirectStats PRIVATE include)
target_link_libraries(OpenWareDirectStats PRIVATE Qt6::Widgets)

set_target_properties(OpenWareDirectStats PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

include(GNUInstallDirs)
install(TARGETS OpenWareDirectStats RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.DirectStats.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.DirectStats.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.DirectStats.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
