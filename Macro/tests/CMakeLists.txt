# Unit tests for OpenWare Macro.
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)

add_executable(test_macromodel test_macromodel.cpp ../src/macrodoc.cpp)
target_include_directories(test_macromodel PRIVATE ../include)
target_link_libraries(test_macromodel PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME macromodel COMMAND test_macromodel)

add_executable(test_hotkeyparse test_hotkeyparse.cpp ../src/x11hotkeys.cpp)
target_include_directories(test_hotkeyparse PRIVATE ../include)
target_link_libraries(test_hotkeyparse PRIVATE Qt6::Widgets Qt6::Test X11 Xtst)
add_test(NAME hotkeyparse COMMAND test_hotkeyparse)
