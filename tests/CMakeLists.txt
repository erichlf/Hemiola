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

add_executable(HemiolaTest HemiolaTest.cpp)
target_link_libraries(HemiolaTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET HemiolaTest)
set_target_properties(HemiolaTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(ShutdownStateTest ShutdownStateTest.cpp)
target_link_libraries(ShutdownStateTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET ShutdownStateTest)
set_target_properties(ShutdownStateTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(USBHIDTest USBHIDTest.cpp)
target_link_libraries(USBHIDTest fakes hemiolalib GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET USBHIDTest)
set_target_properties(USBHIDTest
    PROPERTIES
    CXX_STANDARD 17
    )
