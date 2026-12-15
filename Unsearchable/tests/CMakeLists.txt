# Unit tests for OpenWare Unsearchable.
find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Test)

add_executable(test_query test_query.cpp ../src/entry.cpp)
target_include_directories(test_query PRIVATE ../include)
target_link_libraries(test_query PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME query COMMAND test_query)

add_executable(test_database test_database.cpp ../src/database.cpp ../src/entry.cpp)
target_include_directories(test_database PRIVATE ../include)
target_link_libraries(test_database PRIVATE Qt6::Widgets Qt6::Sql Qt6::Test)
add_test(NAME database COMMAND test_database)

add_executable(test_indexer test_indexer.cpp ../src/indexer.cpp ../src/database.cpp ../src/entry.cpp ../include/indexer.h)
target_include_directories(test_indexer PRIVATE ../include)
target_link_libraries(test_indexer PRIVATE Qt6::Widgets Qt6::Sql Qt6::Test)
add_test(NAME indexer COMMAND test_indexer)
