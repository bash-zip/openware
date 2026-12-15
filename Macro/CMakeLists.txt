cmake_minimum_required(VERSION 3.16)

project(OpenWareMacro VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(OPENWARE_BUILD_X11 "Build X11 record/replay support (recommended)" ON)
option(OPENWARE_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(APP_SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/actionlistdialog.cpp
    src/macrodoc.cpp
)
set(APP_HEADERS
    include/mainwindow.h
    include/actionlistdialog.h
    include/macrodoc.h
    include/macroglobals.h
)

set(APP_LIBS Qt6::Widgets)

if(OPENWARE_BUILD_X11)
    find_path(X11_INCLUDE_DIR X11/Xlib.h REQUIRED)
    find_library(X11_LIB X11 REQUIRED)
    find_library(XTST_LIB Xtst REQUIRED)
    add_definitions(-DOW_HAVE_X11=1)
    list(APPEND APP_SOURCES src/x11recorder.cpp src/x11player.cpp src/x11hotkeys.cpp)
    list(APPEND APP_HEADERS include/x11recorder.h include/x11player.h include/x11hotkeys.h)
    list(APPEND APP_LIBS ${X11_LIB} ${XTST_LIB})
endif()

add_executable(OpenWareMacro ${APP_SOURCES} ${APP_HEADERS} resources/macro.qrc)
target_include_directories(OpenWareMacro PRIVATE include)
target_link_libraries(OpenWareMacro PRIVATE ${APP_LIBS})

set_target_properties(OpenWareMacro PROPERTIES
    MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")

# Install rules
include(GNUInstallDirs)
install(TARGETS OpenWareMacro RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/com.openware.Macro.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/com.openware.Macro.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES icons/com.openware.Macro.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(OPENWARE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
