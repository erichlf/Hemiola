cmake_minimum_required(VERSION 3.12)

project(hemiola VERSION 0.0.1)

set(PROJECT_HOMEPAGE_URL "https://github.com/erichlf/Hemiola")

option(BUILD_SHARED_LIBS "Build as shared library" ON)

include(cmake/External.cmake)

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SYSTEMD QUIET IMPORTED_TARGET libsystemd)
endif()
if(TARGET PkgConfig::SYSTEMD)
    set(SYSTEMD_TARGET PkgConfig::SYSTEMD)
else()
    find_library(SYSTEMD_LIBRARY systemd)
    find_path(SYSTEMD_INCLUDE_DIR systemd/sd-journal.h)
    if(NOT SYSTEMD_LIBRARY OR NOT SYSTEMD_INCLUDE_DIR)
        message(FATAL_ERROR "libsystemd not found. Install libsystemd-dev (Debian/Ubuntu).")
    endif()
    set(SYSTEMD_TARGET ${SYSTEMD_LIBRARY})
    set(SYSTEMD_INCLUDE_DIRS ${SYSTEMD_INCLUDE_DIR})
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pthread")

##################  create a hemiola library ##################
add_library(hemiolalib
    SHARED
    src/Hemiola.cpp
    src/HID.cpp
    src/Keyboard.cpp
    src/KeyChords.cpp
    src/KeyTable.cpp
    src/KeyboardEvents.cpp
    src/Logger.cpp
    src/OutputHID.cpp
    src/USBHID.cpp
    )

add_dependencies(hemiolalib ${EXTERNAL_DEPENDENCIES})

target_link_libraries(hemiolalib ${EXTERNAL_LIBS} ${SYSTEMD_TARGET})

target_include_directories(hemiolalib
    PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    ${EXTERNAL_INCLUDE_DIRS}
    ${SYSTEMD_INCLUDE_DIRS}
    )

set_target_properties(hemiolalib
    PROPERTIES
    CXX_STANDARD 17
    )
target_compile_options(hemiolalib PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Werror -Wno-psabi>
    )

##################   create the executable for hemiola ##################
add_executable(hemiola src/hemiola.cpp)

target_link_libraries(hemiola PRIVATE hemiolalib)

target_include_directories(hemiolalib
    PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    )

set_target_properties(hemiola
    PROPERTIES
    CXX_STANDARD 17
    )
target_compile_options(hemiola PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Werror -Wconversion -Wno-psabi>
    )

find_package(GTest 1.8)

if((TARGET GTest::GTest) AND (TARGET GTest::Main))
    include(CTest)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
