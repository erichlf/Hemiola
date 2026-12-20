# Verifies cmake --install installs the binary, config, systemd units, sysusers and udev files.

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

file(REMOVE_RECURSE "${DESTDIR}")
execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "DESTDIR=${DESTDIR}" ${CMAKE_COMMAND} --install "${BUILD_DIR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "cmake --install failed (${result}):\n${output}\n${error}")
endif()

set(hemiola_bin "${DESTDIR}${BINDIR}/hemiola")
set(usb_bin "${DESTDIR}${BINDIR}/hemiola_usb")
set(settings "${DESTDIR}${SYSCONFDIR}/hemiola/settings.yml")
set(hemiola_unit "${DESTDIR}${PREFIX}/lib/systemd/system/hemiola.service")
set(gadget_unit "${DESTDIR}${PREFIX}/lib/systemd/system/hemiola-gadget.service")
set(sysusers_file "${DESTDIR}${PREFIX}/lib/sysusers.d/hemiola.conf")
set(udev_file "${DESTDIR}${PREFIX}/lib/udev/rules.d/99-hemiola.rules")
set(hemiola_lib "${DESTDIR}${FULL_LIBDIR}/libhemiolalib.so")

require_executable("${hemiola_bin}")
require_executable("${usb_bin}")
require_file("${settings}")
require_file("${hemiola_unit}")
require_file("${gadget_unit}")
require_file("${sysusers_file}")
require_file("${udev_file}")
require_file("${hemiola_lib}")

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
