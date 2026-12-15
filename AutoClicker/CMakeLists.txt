cmake_minimum_required(VERSION 3.16)

project(OpenWareAutoClicker VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_X11 "Build X11 click injection support (recommended)" ON)
option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(APP_SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/clickplan.cpp
)
set(APP_HEADERS
    include/mainwindow.h
    include/clickplan.h
)

set(APP_LIBS Qt6::Widgets)

if(OPENWARE_BUILD_X11)
    find_path(X11_INCLUDE_DIR X11/Xlib.h REQUIRED)
    find_library(X11_LIB X11 REQUIRED)
    find_library(XTST_LIB Xtst REQUIRED)
    add_definitions(-DOW_HAVE_X11=1)
    list(APPEND APP_SOURCES src/x11clicker.cpp src/x11hotkey.cpp)
    list(APPEND APP_HEADERS include/x11clicker.h include/x11hotkey.h)
    list(APPEND APP_LIBS ${X11_LIB} ${XTST_LIB})
endif()

add_executable(OpenWareAutoClicker ${APP_SOURCES} ${APP_HEADERS} resources/autoclicker.qrc)
target_include_directories(OpenWareAutoClicker PRIVATE include)
target_link_libraries(OpenWareAutoClicker PRIVATE ${APP_LIBS})

set_target_properties(OpenWareAutoClicker PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

include(GNUInstallDirs)
install(TARGETS OpenWareAutoClicker RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.AutoClicker.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.AutoClicker.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.AutoClicker.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
