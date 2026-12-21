find_package(GTest 1.8 REQUIRED)

add_subdirectory(fakes)

add_executable(KeyTableTest KeyTableTest.cpp)
target_link_libraries(KeyTableTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET KeyTableTest)
set_target_properties(KeyTableTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(KeyboardEventTest KeyboardEventTest.cpp)
target_link_libraries(KeyboardEventTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET KeyboardEventTest)
set_target_properties(KeyboardEventTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(HemiolaTest HemiolaTest.cpp)
target_link_libraries(HemiolaTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET HemiolaTest)
set_target_properties(HemiolaTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(KeyChordsTest KeyChordsTest.cpp)
target_link_libraries(KeyChordsTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET KeyChordsTest WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_target_properties(KeyChordsTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(LoggerTest LoggerTest.cpp)
target_link_libraries(LoggerTest hemiolalib hemiola_sanitizers GTest::GTest GTest::Main)
gtest_add_tests(TARGET LoggerTest)
set_target_properties(LoggerTest
    PROPERTIES
    CXX_STANDARD 17
    )
