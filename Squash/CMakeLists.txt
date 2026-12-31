cmake_minimum_required(VERSION 3.16)

project(OpenWareSquash VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBARCHIVE REQUIRED IMPORTED_TARGET libarchive)

add_executable(OpenWareSquash
    src/main.cpp
    src/mainwindow.cpp
    src/archivelib.cpp
    src/archiveworker.h
    include/mainwindow.h
    include/archivelib.h
    resources/squash.qrc
)
target_include_directories(OpenWareSquash PRIVATE include)
target_link_libraries(OpenWareSquash PRIVATE Qt6::Widgets PkgConfig::LIBARCHIVE)

set_target_properties(OpenWareSquash PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

include(GNUInstallDirs)
install(TARGETS OpenWareSquash RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.Squash.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.Squash.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.Squash.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
