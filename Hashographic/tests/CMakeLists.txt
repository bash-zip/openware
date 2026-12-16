# Unit tests for OpenWare Hashographic.
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)

add_executable(test_hasher test_hasher.cpp ../src/hasher.cpp)
target_include_directories(test_hasher PRIVATE ../include)
if(BLAKE3_FOUND)
    target_compile_definitions(test_hasher PRIVATE OW_HAVE_BLAKE3)
    target_link_libraries(test_hasher PRIVATE PkgConfig::BLAKE3)
endif()
target_link_libraries(test_hasher PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME hasher COMMAND test_hasher)
