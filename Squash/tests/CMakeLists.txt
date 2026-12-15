# Unit tests for OpenWare Squash — create/list/extract roundtrips.
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)

add_executable(test_archivelib test_archivelib.cpp ../src/archivelib.cpp)
target_include_directories(test_archivelib PRIVATE ../include)
target_link_libraries(test_archivelib PRIVATE Qt6::Widgets Qt6::Test PkgConfig::LIBARCHIVE)
add_test(NAME archivelib COMMAND test_archivelib)
