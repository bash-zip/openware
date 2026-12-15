# Unit tests for OpenWare Hashographic.
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)

add_executable(test_hasher test_hasher.cpp ../src/hasher.cpp)
target_include_directories(test_hasher PRIVATE ../include)
target_compile_definitions(test_hasher PRIVATE OW_HAVE_BLAKE3)
target_link_libraries(test_hasher PRIVATE Qt6::Widgets Qt6::Test ${BLAKE3_LINK})
find_library(BLAKE3_LIB blake3)
if(BLAKE3_LIB)
    target_link_libraries(test_hasher PRIVATE ${BLAKE3_LIB})
endif()
add_test(NAME hasher COMMAND test_hasher)
