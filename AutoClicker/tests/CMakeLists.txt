# Unit tests for OpenWare AutoClicker.
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)

add_executable(test_clickplan test_clickplan.cpp ../src/clickplan.cpp)
target_include_directories(test_clickplan PRIVATE ../include)
target_link_libraries(test_clickplan PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME clickplan COMMAND test_clickplan)
