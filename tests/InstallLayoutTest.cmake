# Verifies cmake --install installs the binary, versioned private library
# with symlinks, headers, config, systemd units, sysusers and udev files,
# preserves local settings on reinstall, rewrites unit paths for a relocated
# --prefix install, and maps a /usr prefix's units to /lib/systemd/system.

function(require_file path)
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "Expected installed file missing: ${path}")
    endif()
endfunction()

function(require_executable path)
    require_file("${path}")
    execute_process(COMMAND test -x "${path}" RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Expected installed executable: ${path}")
    endif()
endfunction()

function(require_text file needle)
    file(READ "${file}" content)
    string(FIND "${content}" "${needle}" index)
    if(index EQUAL -1)
        message(FATAL_ERROR "Expected '${needle}' in ${file}")
    endif()
endfunction()

function(require_symlink path target)
    execute_process(COMMAND test -L "${path}" RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Expected symlink: ${path}")
    endif()
    execute_process(COMMAND readlink "${path}" OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT actual STREQUAL target)
        message(FATAL_ERROR "Expected ${path} -> ${target}, got ${actual}")
    endif()
endfunction()

function(require_mode file expected)
    execute_process(
        COMMAND stat -c %a "${file}"
        OUTPUT_VARIABLE actual
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0 OR NOT actual STREQUAL expected)
        message(FATAL_ERROR "Expected mode ${expected} on ${file}, got '${actual}'")
    endif()
endfunction()

function(require_private_library libdir)
    require_file("${libdir}/libhemiolalib.so.0.0.1")
    require_symlink("${libdir}/libhemiolalib.so.0" "libhemiolalib.so.0.0.1")
    require_symlink("${libdir}/libhemiolalib.so" "libhemiolalib.so.0")
endfunction()

function(run_install destdir)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env "DESTDIR=${destdir}" ${CMAKE_COMMAND} --install "${BUILD_DIR}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "cmake --install failed (${result}):\n${output}\n${error}")
    endif()
endfunction()

file(REMOVE_RECURSE "${DESTDIR}")
run_install("${DESTDIR}")

set(hemiola_bin "${DESTDIR}${BINDIR}/hemiola")
set(usb_bin "${DESTDIR}${BINDIR}/hemiola_usb")
set(settings "${DESTDIR}${SYSCONFDIR}/hemiola/settings.yml")
if(PREFIX STREQUAL "/usr" OR PREFIX STREQUAL "/usr/")
    set(systemd_dir "/lib/systemd/system")
else()
    set(systemd_dir "${PREFIX}/lib/systemd/system")
endif()
set(hemiola_unit "${DESTDIR}${systemd_dir}/hemiola.service")
set(gadget_unit "${DESTDIR}${systemd_dir}/hemiola-gadget.service")
set(sysusers_file "${DESTDIR}${PREFIX}/lib/sysusers.d/hemiola.conf")
set(udev_file "${DESTDIR}${PREFIX}/lib/udev/rules.d/99-hemiola.rules")
require_executable("${hemiola_bin}")
require_executable("${usb_bin}")
require_file("${settings}")
require_text("${settings}" "log_level: info")
require_text("${settings}" "chord_threshold_ms: 50")
require_file("${hemiola_unit}")
require_file("${gadget_unit}")
require_file("${sysusers_file}")
require_file("${udev_file}")
require_private_library("${DESTDIR}${FULL_LIBDIR}/hemiola")

file(GLOB public_headers "${SOURCE_DIR}/include/*.h")
if(NOT public_headers)
    message(FATAL_ERROR "No public headers found in ${SOURCE_DIR}/include")
endif()
foreach(header ${public_headers})
    get_filename_component(name "${header}" NAME)
    require_file("${DESTDIR}${INCLUDEDIR}/${name}")
endforeach()

require_text("${hemiola_unit}" "ExecStart=${BINDIR}/hemiola")
require_text("${hemiola_unit}" "User=hemiola")
require_text("${hemiola_unit}" "Group=hemiola")
require_text("${hemiola_unit}" "SupplementaryGroups=input")
require_text("${hemiola_unit}" "After=hemiola-gadget.service")
require_text("${hemiola_unit}" "Requires=hemiola-gadget.service")
require_text("${hemiola_unit}" "Type=simple")
require_text("${hemiola_unit}" "Restart=on-failure")
require_text("${hemiola_unit}" "RestartSec=5")

require_text("${gadget_unit}" "ExecStart=${BINDIR}/hemiola_usb")
require_text("${gadget_unit}" "Type=oneshot")
require_text("${gadget_unit}" "RemainAfterExit=yes")

require_text("${sysusers_file}" "u hemiola")
require_text("${udev_file}" "KERNEL==\"hidg0\", GROUP=\"hemiola\", MODE=\"0660\"")

# Reinstalling must keep local settings edits.
file(APPEND "${settings}" "\n# local edit preserved across reinstall\n")
run_install("${DESTDIR}")
require_text("${settings}" "# local edit preserved across reinstall")

# An untouched pre-50 ms settings file migrates to the shipped file on reinstall.
file(READ "${SOURCE_DIR}/tests/fixtures/settings-pre-50ms.yml" old_settings_content)
file(WRITE "${settings}" "${old_settings_content}")
execute_process(COMMAND chmod 0640 "${settings}" RESULT_VARIABLE chmod_result)
if(NOT chmod_result EQUAL 0)
    message(FATAL_ERROR "chmod failed for ${settings}")
endif()
run_install("${DESTDIR}")
file(READ "${SOURCE_DIR}/config/settings.yml" shipped_settings_content)
file(READ "${settings}" migrated_settings_content)
if(NOT migrated_settings_content STREQUAL shipped_settings_content)
    message(FATAL_ERROR "Expected untouched pre-50 ms settings to migrate to shipped settings")
endif()
require_text("${settings}" "chord_threshold_ms: 50")
require_mode("${settings}" "640")

# An edited settings file survives reinstall byte for byte.
file(READ "${settings}" edited_settings_content)
string(REPLACE "chord_threshold_ms: 50" "chord_threshold_ms: 75"
    edited_settings_content "${edited_settings_content}")
string(REPLACE "# Chord threshold in milliseconds: positive integer."
    "# edited threshold comment" edited_settings_content "${edited_settings_content}")
file(WRITE "${settings}" "${edited_settings_content}")
run_install("${DESTDIR}")
file(READ "${settings}" preserved_settings_content)
if(NOT preserved_settings_content STREQUAL edited_settings_content)
    message(FATAL_ERROR "Expected edited settings to be preserved across reinstall")
endif()
require_text("${settings}" "chord_threshold_ms: 75")
require_text("${settings}" "# edited threshold comment")

# An unreadable existing settings file stays unchanged and install succeeds.
execute_process(COMMAND id -u OUTPUT_VARIABLE current_uid OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT current_uid STREQUAL "0")
    file(READ "${settings}" unreadable_settings_content)
    execute_process(COMMAND chmod 000 "${settings}" RESULT_VARIABLE chmod_result)
    if(NOT chmod_result EQUAL 0)
        message(FATAL_ERROR "chmod failed for ${settings}")
    endif()
    run_install("${DESTDIR}")
    execute_process(COMMAND chmod 0600 "${settings}" RESULT_VARIABLE chmod_result)
    if(NOT chmod_result EQUAL 0)
        message(FATAL_ERROR "chmod failed for ${settings}")
    endif()
    file(READ "${settings}" after_unreadable_content)
    if(NOT after_unreadable_content STREQUAL unreadable_settings_content)
        message(FATAL_ERROR "Expected unreadable settings to stay unchanged across install")
    endif()
endif()

# A relocated --prefix install moves binary, library, headers and units,
# but settings stay at the configured sysconfdir matching HEMIOLA_CONFIG_PATH.
set(alt_destdir "${DESTDIR}-alt")
file(REMOVE_RECURSE "${alt_destdir}")
run_install("${alt_destdir}" --prefix "${ALT_PREFIX}")

set(alt_hemiola_bin "${alt_destdir}${ALT_BINDIR}/hemiola")
set(alt_usb_bin "${alt_destdir}${ALT_BINDIR}/hemiola_usb")
set(alt_unit "${alt_destdir}${ALT_PREFIX}/lib/systemd/system/hemiola.service")
set(alt_gadget_unit "${alt_destdir}${ALT_PREFIX}/lib/systemd/system/hemiola-gadget.service")
set(alt_settings "${alt_destdir}${SYSCONFDIR}/hemiola/settings.yml")

require_executable("${alt_hemiola_bin}")
require_executable("${alt_usb_bin}")
require_private_library("${alt_destdir}${ALT_LIBDIR}/hemiola")
require_file("${alt_settings}")
require_file("${alt_destdir}${ALT_INCLUDEDIR}/Hemiola.h")
require_text("${alt_unit}" "ExecStart=${ALT_BINDIR}/hemiola")
require_text("${alt_gadget_unit}" "ExecStart=${ALT_BINDIR}/hemiola_usb")

# A /usr prefix install puts units in /lib/systemd/system (Bullseye lintian),
# while the configured sysconfdir stays at the configure-time location.
set(usr_destdir "${DESTDIR}-usr")
file(REMOVE_RECURSE "${usr_destdir}")
run_install("${usr_destdir}" --prefix "${USR_PREFIX}")

set(usr_hemiola_bin "${usr_destdir}${USR_BINDIR}/hemiola")
set(usr_usb_bin "${usr_destdir}${USR_BINDIR}/hemiola_usb")
set(usr_unit "${usr_destdir}/lib/systemd/system/hemiola.service")
set(usr_gadget_unit "${usr_destdir}/lib/systemd/system/hemiola-gadget.service")

require_executable("${usr_hemiola_bin}")
require_executable("${usr_usb_bin}")
require_private_library("${usr_destdir}${USR_LIBDIR}/hemiola")
require_file("${usr_destdir}${USR_INCLUDEDIR}/Hemiola.h")
require_file("${usr_unit}")
require_file("${usr_gadget_unit}")
if(EXISTS "${usr_destdir}${USR_PREFIX}/lib/systemd/system/hemiola.service")
    message(FATAL_ERROR "Unit installed under /usr/lib/systemd/system for /usr prefix")
endif()
