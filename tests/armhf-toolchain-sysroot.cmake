# Verifies the armhf toolchain takes HEMIOLA_ARMHF_SYSROOT from the
# environment when set, falls back to $HOME/opt/raspbian-bullseye-armhf,
# and still honors a -DHEMIOLA_ARMHF_SYSROOT cache override.
if(QUERY_MODE)
    if(CLEAR_ENV)
        unset(ENV{HEMIOLA_ARMHF_SYSROOT})
    endif()
    include("${CMAKE_CURRENT_LIST_DIR}/../cmake/toolchains/armhf-raspberrypi.cmake")
    message("SYSROOT=${HEMIOLA_ARMHF_SYSROOT}")
else()
    set(self "${CMAKE_CURRENT_LIST_FILE}")

    function(check_sysroot expected)
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E env
                "HOME=/expected/home"
                "HEMIOLA_ARMHF_SYSROOT=/env/sysroot"
                ${CMAKE_COMMAND} -DQUERY_MODE=1 ${ARGN} -P "${self}"
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE error
        )
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "toolchain query failed (${result}):\n${output}\n${error}")
        endif()
        string(REPLACE "\n" ";" output_lines "${output}${error}")
        list(FIND output_lines "SYSROOT=${expected}" index)
        if(index EQUAL -1)
            message(FATAL_ERROR "Expected SYSROOT=${expected}, got:\n${output}${error}")
        endif()
    endfunction()

    check_sysroot("/env/sysroot")
    check_sysroot("/expected/home/opt/raspbian-bullseye-armhf" -DCLEAR_ENV=1)
    check_sysroot("/cli/sysroot" -DHEMIOLA_ARMHF_SYSROOT=/cli/sysroot)
endif()
