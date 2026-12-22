find_package(GTest 1.8 REQUIRED)

add_subdirectory(fakes)

add_executable(KeyTableTest KeyTableTest.cpp)
target_link_libraries(KeyTableTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET KeyTableTest)
set_target_properties(KeyTableTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(KeyboardEventTest KeyboardEventTest.cpp)
target_link_libraries(KeyboardEventTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET KeyboardEventTest)
set_target_properties(KeyboardEventTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(KeyMapLoaderTest KeyMapLoaderTest.cpp)
target_link_libraries(KeyMapLoaderTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
target_compile_definitions(KeyMapLoaderTest PRIVATE
    TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    )
gtest_add_tests(TARGET KeyMapLoaderTest)
set_target_properties(KeyMapLoaderTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(HemiolaTest HemiolaTest.cpp)
target_link_libraries(HemiolaTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET HemiolaTest)
set_target_properties(HemiolaTest
    PROPERTIES
    CXX_STANDARD 17
    )
