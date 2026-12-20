cmake_minimum_required(VERSION 3.12)

project(hemiola VERSION 0.0.1)

set(PROJECT_HOMEPAGE_URL "https://github.com/erichlf/Hemiola")

include(GNUInstallDirs)

option(BUILD_SHARED_LIBS "Build as shared library" ON)
option(HEMIOLA_ENABLE_SANITIZERS "Build first-party targets with ASan and UBSan" OFF)

# First-party targets must link this explicitly; PRIVATE on hemiolalib so nothing propagates to consumers.
add_library(hemiola_sanitizers INTERFACE)
if(HEMIOLA_ENABLE_SANITIZERS)
    target_compile_options(hemiola_sanitizers INTERFACE
        -fsanitize=address,undefined
        )
    target_link_libraries(hemiola_sanitizers INTERFACE
        -fsanitize=address,undefined
        )
endif()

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

target_compile_definitions(hemiolalib PRIVATE
    HEMIOLA_CONFIG_PATH="${CMAKE_INSTALL_FULL_SYSCONFDIR}/hemiola/settings.yml"
    )

target_link_libraries(hemiolalib PRIVATE hemiola_sanitizers ${EXTERNAL_LIBS} ${SYSTEMD_TARGET})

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

target_link_libraries(hemiola PRIVATE hemiolalib hemiola_sanitizers)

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
    set(MEMORYCHECK_COMMAND_OPTIONS "--leak-check=full --errors-for-leak-kinds=all --error-exitcode=1" CACHE STRING "Options passed to valgrind by ctest -T memcheck")
    include(CTest)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

set(HEMIOLA_INSTALL_FULL_BINDIR "${CMAKE_INSTALL_FULL_BINDIR}")
configure_file(systemd/hemiola.service.in
               "${CMAKE_CURRENT_BINARY_DIR}/hemiola.service" @ONLY)
configure_file(systemd/hemiola-gadget.service.in
               "${CMAKE_CURRENT_BINARY_DIR}/hemiola-gadget.service" @ONLY)

install(TARGETS hemiola hemiolalib
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
set_target_properties(hemiola PROPERTIES
        INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
install(PROGRAMS hid/hemiola_usb DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/hemiola.service"
              "${CMAKE_CURRENT_BINARY_DIR}/hemiola-gadget.service"
              DESTINATION "lib/systemd/system")
# Absolute so the installed file matches the compiled-in HEMIOLA_CONFIG_PATH
# (/etc, not /usr/etc, when the prefix is /usr).
install(FILES config/settings.yml
        DESTINATION "${CMAKE_INSTALL_FULL_SYSCONFDIR}/hemiola")
install(FILES sysusers.d/hemiola.conf DESTINATION "lib/sysusers.d")
install(FILES udev/99-hemiola.rules DESTINATION "lib/udev/rules.d")
