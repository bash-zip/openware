cmake_minimum_required(VERSION 3.16)

project(OpenWareHashographic VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(APP_SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/hasher.cpp
    src/hashworker.h
    include/mainwindow.h
    include/hasher.h
)
set(APP_LIBS Qt6::Widgets)

# Optional BLAKE3 support.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(BLAKE3 IMPORTED_TARGET libblake3)
endif()
if(BLAKE3_FOUND)
    add_definitions(-DOW_HAVE_BLAKE3=1)
    list(APPEND APP_LIBS PkgConfig::BLAKE3)
    message(STATUS "BLAKE3 support: enabled")
else()
    message(STATUS "BLAKE3 support: disabled (libblake3 not found)")
endif()

add_executable(OpenWareHashographic ${APP_SOURCES} resources/hashographic.qrc)
target_include_directories(OpenWareHashographic PRIVATE include)
target_link_libraries(OpenWareHashographic PRIVATE ${APP_LIBS})

set_target_properties(OpenWareHashographic PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

include(GNUInstallDirs)
install(TARGETS OpenWareHashographic RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.Hashographic.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.Hashographic.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.Hashographic.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
