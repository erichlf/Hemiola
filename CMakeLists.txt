cmake_minimum_required(VERSION 3.12)

project(hemiola VERSION 0.0.1)

set(PROJECT_HOMEPAGE_URL "https://github.com/erichlf/Hemiola")

include(GNUInstallDirs)

set(CMAKE_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE
    WORLD_READ WORLD_EXECUTE)

option(BUILD_SHARED_LIBS "Build as shared library" ON)
option(HEMIOLA_ENABLE_SANITIZERS "Build first-party targets with ASan and UBSan" OFF)
option(HEMIOLA_INSTALL_STRIP "Strip installed hemiola executables and library" OFF)

set(HEMIOLA_HARDENING_COMPILE_OPTIONS
    $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:-fstack-protector-strong>
    $<$<AND:$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>,$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>,$<CONFIG:MinSizeRel>>>:-D_FORTIFY_SOURCE=2>
    )
set(HEMIOLA_HARDENING_LINK_FLAGS "-Wl,-z,relro,-z,now")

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
    src/KeyMapLoader.cpp
    src/KeyTable.cpp
    src/KeyboardEvents.cpp
    src/Logger.cpp
    src/OutputHID.cpp
    src/Settings.cpp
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
    VERSION ${PROJECT_VERSION}
    SOVERSION 1
    LINK_FLAGS "${HEMIOLA_HARDENING_LINK_FLAGS}"
    )
target_compile_options(hemiolalib PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Werror -Wno-psabi>
    ${HEMIOLA_HARDENING_COMPILE_OPTIONS}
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
    POSITION_INDEPENDENT_CODE ON
    LINK_FLAGS "${HEMIOLA_HARDENING_LINK_FLAGS}"
    )
target_compile_options(hemiola PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Werror -Wconversion -Wno-psabi>
    ${HEMIOLA_HARDENING_COMPILE_OPTIONS}
    )

##################   create the dashboard core and executable   ##################
add_library(hemiola_dashboard_core STATIC
    src/Dashboard.cpp
    src/DashboardHttp.cpp
    src/DashboardPage.cpp
    src/DashboardValidation.cpp
    src/DashboardYaml.cpp
    )
target_include_directories(hemiola_dashboard_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hemiola_dashboard_core PUBLIC hemiolalib PRIVATE hemiola_sanitizers)
add_dependencies(hemiola_dashboard_core httplib)
set_target_properties(hemiola_dashboard_core
    PROPERTIES
    CXX_STANDARD 17
    POSITION_INDEPENDENT_CODE ON
    )
target_compile_options(hemiola_dashboard_core PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Werror -Wno-psabi>
    $<$<CXX_COMPILER_ID:GNU>:-Wno-error=maybe-uninitialized>
    ${HEMIOLA_HARDENING_COMPILE_OPTIONS}
    )

add_executable(hemiola-dashboard src/dashboard_main.cpp)
target_include_directories(hemiola-dashboard PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(hemiola-dashboard PRIVATE hemiola_dashboard_core hemiolalib hemiola_sanitizers)
add_dependencies(hemiola-dashboard httplib)
set_target_properties(hemiola-dashboard
    PROPERTIES
    CXX_STANDARD 17
    POSITION_INDEPENDENT_CODE ON
    LINK_FLAGS "${HEMIOLA_HARDENING_LINK_FLAGS}"
    )
target_compile_options(hemiola-dashboard PRIVATE
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -Werror -Wno-psabi>
    ${HEMIOLA_HARDENING_COMPILE_OPTIONS}
    )

find_package(GTest 1.8)

if((TARGET GTest::GTest) AND (TARGET GTest::Main))
    set(MEMORYCHECK_COMMAND_OPTIONS "--leak-check=full --errors-for-leak-kinds=all --error-exitcode=1" CACHE STRING "Options passed to valgrind by ctest -T memcheck")
    include(CTest)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

install(TARGETS hemiola hemiola-dashboard hemiolalib
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/hemiola")
set_target_properties(hemiola hemiola-dashboard PROPERTIES
        INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}/hemiola")
install(PROGRAMS hid/hemiola_usb DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        FILES_MATCHING PATTERN "*.h")
# Units are generated at install time so `cmake --install --prefix` rewrites
# ExecStart to the effective install prefix.
install(CODE "
    if(IS_ABSOLUTE \"${CMAKE_INSTALL_BINDIR}\")
        set(hemiola_bindir \"${CMAKE_INSTALL_BINDIR}\")
    else()
        set(hemiola_bindir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
    endif()
    if(\"\${CMAKE_INSTALL_PREFIX}\" STREQUAL \"/usr\" OR \"\${CMAKE_INSTALL_PREFIX}\" STREQUAL \"/usr/\")
        set(systemd_root \"\$ENV{DESTDIR}/lib/systemd\")
    else()
        set(systemd_root \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/lib/systemd\")
    endif()
    set(unit_dir \"\${systemd_root}/system\")
    file(MAKE_DIRECTORY \"\${unit_dir}\")
    foreach(unit hemiola hemiola-gadget hemiola-dashboard)
        file(READ \"${CMAKE_CURRENT_SOURCE_DIR}/systemd/\${unit}.service.in\" content)
        string(REPLACE \"@HEMIOLA_INSTALL_FULL_BINDIR@\" \"\${hemiola_bindir}\" content \"\${content}\")
        file(WRITE \"\${unit_dir}/\${unit}.service\" \"\${content}\")
        execute_process(
            COMMAND chmod 0644 \"\${unit_dir}/\${unit}.service\"
            RESULT_VARIABLE chmod_result)
        if(NOT chmod_result EQUAL 0)
            message(FATAL_ERROR \"chmod failed for \${unit_dir}/\${unit}.service (status \${chmod_result})\")
        endif()
    endforeach()
    execute_process(COMMAND chmod 0755 \"\${systemd_root}\" \"\${unit_dir}\")
")
# Absolute so the installed file matches the compiled-in HEMIOLA_CONFIG_PATH
# (/etc, not /usr/etc, when the prefix is /usr). Migrate an untouched pre-100 ms
# file on reinstall; keep local edits. The hash below is the SHA256 of the
# previously shipped 50 ms config/settings.yml, preserved byte-for-byte as
# tests/fixtures/settings-pre-50ms.yml. On a future default change, hash the
# previously shipped fixture with sha256sum and update the hash below.
install(CODE "
    set(settings_dir \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_SYSCONFDIR}/hemiola\")
    set(settings_file \"\${settings_dir}/settings.yml\")
    execute_process(
        COMMAND test -e \"\${settings_file}\"
        RESULT_VARIABLE settings_exists_result)
    if(NOT settings_exists_result EQUAL 0)
        file(INSTALL DESTINATION \"${CMAKE_INSTALL_FULL_SYSCONFDIR}/hemiola\" TYPE FILE
             FILES \"${CMAKE_CURRENT_SOURCE_DIR}/config/settings.yml\")
    else()
        execute_process(
            COMMAND sha256sum \"\${settings_file}\"
            OUTPUT_VARIABLE settings_hash_output
            RESULT_VARIABLE settings_hash_result
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        set(settings_hash \"\")
        if(settings_hash_result EQUAL 0)
            string(REGEX MATCH \"^[0-9a-f]+\" settings_hash \"\${settings_hash_output}\")
        endif()
        if(settings_hash STREQUAL \"3407b004b6d1af403080527a3cba0d277f5e9d074a8493ae33215b572378719a\")
            file(READ \"${CMAKE_CURRENT_SOURCE_DIR}/config/settings.yml\" settings_content)
            file(WRITE \"\${settings_file}\" \"\${settings_content}\")
        endif()
    endif()
")
# Pi settings directory, owned by pi and writable by the hemiola service group.
install(CODE "
    set(pi_settings_dir \"\$ENV{DESTDIR}/home/pi/hemiola\")
    file(MAKE_DIRECTORY \"\${pi_settings_dir}\")
    execute_process(COMMAND chmod 0770 \"\${pi_settings_dir}\" RESULT_VARIABLE chmod_result)
    if(NOT chmod_result EQUAL 0)
        message(FATAL_ERROR \"chmod failed for \${pi_settings_dir}\")
    endif()
    execute_process(COMMAND id -u pi RESULT_VARIABLE pi_user_result OUTPUT_QUIET ERROR_QUIET)
    if(pi_user_result EQUAL 0)
        execute_process(COMMAND chown pi \"\${pi_settings_dir}\" RESULT_VARIABLE chown_result)
        if(NOT chown_result EQUAL 0)
            message(FATAL_ERROR \"chown failed for \${pi_settings_dir}\")
        endif()
    endif()
    execute_process(COMMAND getent group hemiola RESULT_VARIABLE hemiola_group_result OUTPUT_QUIET ERROR_QUIET)
    if(hemiola_group_result EQUAL 0)
        execute_process(COMMAND chgrp hemiola \"\${pi_settings_dir}\" RESULT_VARIABLE chgrp_result)
        if(NOT chgrp_result EQUAL 0)
            message(FATAL_ERROR \"chgrp failed for \${pi_settings_dir}\")
        endif()
    endif()
")
install(FILES sysusers.d/hemiola.conf DESTINATION "lib/sysusers.d")
install(FILES udev/99-hemiola.rules DESTINATION "lib/udev/rules.d")

install(FILES packaging/debian/copyright
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/hemiola")
install(FILES packaging/debian/hemiola.lintian-overrides
    DESTINATION "${CMAKE_INSTALL_DATADIR}/lintian/overrides"
    RENAME hemiola)

# Generate man pages from PROJECT_VERSION and compress them with the changelog
# at install time so they follow --prefix.
configure_file(packaging/man/hemiola.1.in "${CMAKE_CURRENT_BINARY_DIR}/man/hemiola.1" @ONLY)
configure_file(packaging/man/hemiola_usb.1.in "${CMAKE_CURRENT_BINARY_DIR}/man/hemiola_usb.1" @ONLY)
install(CODE "
    set(doc_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATAROOTDIR}/doc/hemiola\")
    set(man_root \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_MANDIR}\")
    set(man_dir \"\${man_root}/man1\")
    file(MAKE_DIRECTORY \"\${doc_dir}\" \"\${man_dir}\")
    foreach(pair
            \"${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/changelog|\${doc_dir}/changelog.Debian.gz\"
            \"${CMAKE_CURRENT_BINARY_DIR}/man/hemiola.1|\${man_dir}/hemiola.1.gz\"
            \"${CMAKE_CURRENT_BINARY_DIR}/man/hemiola_usb.1|\${man_dir}/hemiola_usb.1.gz\")
        string(REPLACE \"|\" \";\" parts \"\${pair}\")
        list(GET parts 0 input)
        list(GET parts 1 output)
        execute_process(
            COMMAND gzip -9nc
            INPUT_FILE \"\${input}\"
            OUTPUT_FILE \"\${output}\"
            RESULT_VARIABLE result)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR \"gzip failed for \${input} (status \${result})\")
        endif()
        execute_process(
            COMMAND chmod 0644 \"\${output}\"
            RESULT_VARIABLE chmod_result)
        if(NOT chmod_result EQUAL 0)
            message(FATAL_ERROR \"chmod failed for \${output} (status \${chmod_result})\")
        endif()
    endforeach()
    execute_process(COMMAND chmod 0755 \"\${doc_dir}\" \"\${man_root}\" \"\${man_dir}\")
")

if(HEMIOLA_INSTALL_STRIP)
    install(CODE "
        if(IS_ABSOLUTE \"${CMAKE_INSTALL_BINDIR}\")
            set(bin_dir \"${CMAKE_INSTALL_BINDIR}\")
        else()
            set(bin_dir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
        endif()
        if(IS_ABSOLUTE \"${CMAKE_INSTALL_LIBDIR}\")
            set(lib_dir \"${CMAKE_INSTALL_LIBDIR}\")
        else()
            set(lib_dir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}\")
        endif()
        foreach(target_file
                \"\$ENV{DESTDIR}\${bin_dir}/hemiola\"
                \"\$ENV{DESTDIR}\${bin_dir}/hemiola-dashboard\"
                \"\$ENV{DESTDIR}\${lib_dir}/hemiola/libhemiolalib.so.${PROJECT_VERSION}\")
            execute_process(
                COMMAND \"${CMAKE_STRIP}\" --strip-unneeded \"\${target_file}\"
                RESULT_VARIABLE result)
            if(NOT result EQUAL 0)
                message(FATAL_ERROR \"strip failed for \${target_file} (status \${result})\")
            endif()
        endforeach()
    ")
endif()

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "hemiola")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_DEBIAN_PACKAGE_RELEASE "1")
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
set(CPACK_PACKAGE_CONTACT "Erich L Foster <erichlf@gmail.com>")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Erich L Foster <erichlf@gmail.com>")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "${PROJECT_HOMEPAGE_URL}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Turn any n-key rollover keyboard into a chordable keyboard")
set(CPACK_PACKAGE_DESCRIPTION
    "Hemiola aims to turn any n-key rollover keyboard into a chordable keyboard.")
string(APPEND CPACK_PACKAGE_DESCRIPTION
    "\nInstead of typing one letter at a time one would press multiple letters")
string(APPEND CPACK_PACKAGE_DESCRIPTION
    "\nat the same time and the letters would show as if one had typed the")
string(APPEND CPACK_PACKAGE_DESCRIPTION
    "\nletters in order. The only physical requirements are a usb keyboard and")
string(APPEND CPACK_PACKAGE_DESCRIPTION
    "\na Raspberry Pi Zero.")

if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "amd64")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "arm64")
elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "armv6l" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "armv7l")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "armhf")
else()
    message(FATAL_ERROR "Unsupported architecture for Debian package: ${CMAKE_SYSTEM_PROCESSOR}")
endif()

set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/conffiles"
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/postinst"
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/prerm"
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/postrm"
    )
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)

if(CMAKE_CROSSCOMPILING)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
    set(CPACK_DEBIAN_PACKAGE_DEPENDS
        "libc6 (>= 2.31), libstdc++6 (>= 10), libgcc-s1 (>= 10), libsystemd0 (>= 247)")
else()
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
endif()

include(CPack)
