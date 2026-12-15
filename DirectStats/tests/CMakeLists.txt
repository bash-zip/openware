# Unit tests for OpenWare DirectStats.
find_package(Qt6 REQUIRED COMPONENTS Widgets Test)

add_executable(test_nodes test_nodes.cpp ../src/nodes.cpp)
target_include_directories(test_nodes PRIVATE ../include)
target_link_libraries(test_nodes PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME nodes COMMAND test_nodes)

add_executable(test_scanner test_scanner.cpp ../src/scanner.cpp ../src/nodes.cpp ../include/scanner.h)
target_include_directories(test_scanner PRIVATE ../include)
target_link_libraries(test_scanner PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME scanner COMMAND test_scanner)

add_executable(test_treemap test_treemap.cpp ../src/treemap.cpp ../src/nodes.cpp ../include/treemap.h)
target_include_directories(test_treemap PRIVATE ../include)
target_link_libraries(test_treemap PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME treemap COMMAND test_treemap)
