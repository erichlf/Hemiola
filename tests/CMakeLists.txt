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

add_executable(KeyMapLoaderTest KeyMapLoaderTest.cpp)
target_link_libraries(KeyMapLoaderTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
target_compile_definitions(KeyMapLoaderTest PRIVATE
    TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    )
gtest_add_tests(TARGET KeyMapLoaderTest)
set_target_properties(KeyMapLoaderTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(HemiolaTest HemiolaTest.cpp)
target_include_directories(HemiolaTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(HemiolaTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET HemiolaTest)
set_target_properties(HemiolaTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(ShutdownStateTest ShutdownStateTest.cpp)
target_link_libraries(ShutdownStateTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET ShutdownStateTest)
set_target_properties(ShutdownStateTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(USBHIDTest USBHIDTest.cpp)
target_link_libraries(USBHIDTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
gtest_add_tests(TARGET USBHIDTest)
set_target_properties(USBHIDTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(KeyChordsTest KeyChordsTest.cpp)
target_link_libraries(KeyChordsTest fakes hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
target_compile_definitions(KeyChordsTest PRIVATE HEMIOLA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
gtest_add_tests(TARGET KeyChordsTest WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_target_properties(KeyChordsTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(SettingsTest SettingsTest.cpp)
target_link_libraries(SettingsTest hemiolalib hemiola_sanitizers GTest::GTest GTest::Main)
gtest_add_tests(TARGET SettingsTest WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_target_properties(SettingsTest
    PROPERTIES
    CXX_STANDARD 17
    )

add_executable(DashboardTest DashboardTest.cpp)
target_link_libraries(DashboardTest hemiola_dashboard_core hemiolalib hemiola_sanitizers GTest::GTest GTest::Main -no-pie)
add_dependencies(DashboardTest httplib)
target_compile_definitions(DashboardTest PRIVATE
    HEMIOLA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    )
gtest_add_tests(TARGET DashboardTest WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_target_properties(DashboardTest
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

set(HEMIOLA_ALT_PREFIX "/opt/hemiola-test")
set(HEMIOLA_USR_PREFIX "/usr")
add_test(NAME InstallLayoutTest
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
        -DPROJECT_VERSION=${PROJECT_VERSION}
        -DDESTDIR=${CMAKE_BINARY_DIR}/install-layout-test
        -DPREFIX=${CMAKE_INSTALL_PREFIX}
        -DBINDIR=${CMAKE_INSTALL_FULL_BINDIR}
        -DSYSCONFDIR=${CMAKE_INSTALL_FULL_SYSCONFDIR}
        -DINCLUDEDIR=${CMAKE_INSTALL_FULL_INCLUDEDIR}
        -DFULL_LIBDIR=${CMAKE_INSTALL_FULL_LIBDIR}
        -DREL_LIBDIR=${CMAKE_INSTALL_LIBDIR}
        -DALT_PREFIX=${HEMIOLA_ALT_PREFIX}
        -DALT_BINDIR=${HEMIOLA_ALT_PREFIX}/${CMAKE_INSTALL_BINDIR}
        -DALT_LIBDIR=${HEMIOLA_ALT_PREFIX}/${CMAKE_INSTALL_LIBDIR}
        -DALT_INCLUDEDIR=${HEMIOLA_ALT_PREFIX}/${CMAKE_INSTALL_INCLUDEDIR}
        -DUSR_PREFIX=${HEMIOLA_USR_PREFIX}
        -DUSR_BINDIR=${HEMIOLA_USR_PREFIX}/${CMAKE_INSTALL_BINDIR}
        -DUSR_LIBDIR=${HEMIOLA_USR_PREFIX}/${CMAKE_INSTALL_LIBDIR}
        -DUSR_INCLUDEDIR=${HEMIOLA_USR_PREFIX}/${CMAKE_INSTALL_INCLUDEDIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/InstallLayoutTest.cmake)
set_tests_properties(InstallLayoutTest PROPERTIES LABELS install)

add_test(NAME ArmhfToolchainSysrootTest
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/armhf-toolchain-sysroot.cmake)
set_tests_properties(ArmhfToolchainSysrootTest PROPERTIES LABELS install)
