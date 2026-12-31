cmake_minimum_required(VERSION 3.16)

project(OpenWareImager VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

find_package(PkgConfig REQUIRED)
pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
pkg_check_modules(LZMA REQUIRED IMPORTED_TARGET liblzma)
pkg_check_modules(ZSTD IMPORTED_TARGET libzstd)
if(ZSTD_FOUND)
    add_definitions(-DOW_HAVE_ZSTD=1)
    message(STATUS "zstd support: enabled")
else()
    message(STATUS "zstd support: disabled (libzstd not found)")
endif()

add_executable(OpenWareImager
    src/main.cpp
    src/mainwindow.cpp
    src/imager.cpp
    src/writeworker.h
    include/mainwindow.h
    include/imager.h
    resources/imager.qrc
)
target_include_directories(OpenWareImager PRIVATE include)
target_link_libraries(OpenWareImager PRIVATE Qt6::Widgets PkgConfig::ZLIB PkgConfig::LZMA)
if(ZSTD_FOUND)
    target_link_libraries(OpenWareImager PRIVATE PkgConfig::ZSTD)
endif()

set_target_properties(OpenWareImager PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

include(GNUInstallDirs)
install(TARGETS OpenWareImager RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.Imager.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.Imager.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.Imager.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
