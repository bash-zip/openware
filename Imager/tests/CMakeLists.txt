# Unit tests for OpenWare Imager.
find_package(Qt6 REQUIRED COMPONENTS Core Test)

add_executable(test_imager test_imager.cpp ../src/imager.cpp)
target_include_directories(test_imager PRIVATE ../include)
target_compile_definitions(test_imager PRIVATE OW_HAVE_ZSTD)
target_link_libraries(test_imager PRIVATE Qt6::Core Qt6::Test PkgConfig::ZLIB PkgConfig::LZMA)
if(ZSTD_FOUND)
    target_link_libraries(test_imager PRIVATE PkgConfig::ZSTD)
endif()
add_test(NAME imager COMMAND test_imager)
