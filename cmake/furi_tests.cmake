set(UNIT_TESTS ${UP}/applications/debug/unit_tests/tests)
file(GLOB FURI_SUITE CONFIGURE_DEPENDS ${UNIT_TESTS}/furi/*.c)

# Use the firmware's stdio entry points only in the official stdio test.
# glibc's stdin belongs to the process, not the current Furi thread.
set_source_files_properties(${UNIT_TESTS}/furi/furi_stdio_test.c PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/tests/furi/stdio.h")
set_source_files_properties(${UP}/lib/print/wrappers.c PROPERTIES
    COMPILE_DEFINITIONS "_putchar=upstream_test_putchar")

# Link just the clock, entropy and RTC functions used by Furi. No HAL init.
add_library(furi_test_hal STATIC
    ${CP0}/furi_hal/cp0_platform.c
    ${CP0}/furi_hal/furi_hal_cortex.c
    ${CP0}/furi_hal/furi_hal_random.c
    ${CP0}/furi_hal/furi_hal_rtc.c)
target_link_libraries(furi_test_hal PRIVATE filpper_options)

function(add_furi_tests backend suffix)
    add_executable(furi_official${suffix}
        tests/furi/official.c ${FURI_SUITE} ${UP}/lib/print/wrappers.c)
    target_include_directories(furi_official${suffix} PRIVATE ${UNIT_TESTS})
    add_executable(furi_smoke${suffix} tests/furi_smoke.c)
    add_executable(furi_contracts${suffix} tests/furi/contracts.c)
    foreach(target furi_official${suffix} furi_smoke${suffix} furi_contracts${suffix})
        target_link_libraries(${target} PRIVATE
            -Wl,--start-group ${backend} ${ARGN} furi_test_hal -Wl,--end-group m)
        target_link_options(${target} PRIVATE -Wl,--gc-sections)
        add_test(NAME ${target} COMMAND ${target})
        set_tests_properties(${target} PROPERTIES LABELS "furi" TIMEOUT 60)
    endforeach()
endfunction()

add_furi_tests(furi "" freertos)

# Side-by-side experiments only: the filpper executable always links furi.
option(FILPPER_TEST_LINUX_FURI "Also build the Linux Furi prototype and run the same tests" OFF)
if(FILPPER_TEST_LINUX_FURI)
    set(FILPPER_LINUX_QUEUE_SPIN_US "20" CACHE STRING "Linux queue spin budget in microseconds (0 disables)")
    if(NOT FILPPER_LINUX_QUEUE_SPIN_US MATCHES "^(0|[1-9][0-9]?)$")
        message(FATAL_ERROR "FILPPER_LINUX_QUEUE_SPIN_US must be an integer from 0 to 99")
    endif()
    set(LINUX_FURI ${CP0}/furi_linux)
    set(CORE ${UP}/furi/core)
    add_library(furi_linux STATIC
        ${LINUX_FURI}/thread.c ${LINUX_FURI}/sync.c ${LINUX_FURI}/timer.c ${LINUX_FURI}/queue.c
        ${CORE}/log.c ${CORE}/pubsub.c ${CORE}/record.c ${CORE}/string.c
        ${CORE}/event_loop.c ${CORE}/event_loop_tick.c ${CORE}/event_loop_timer.c
        ${CP0}/furi_override/check.c ${CP0}/furi_override/memmgr.c
        ${CP0}/print/printf_tiny.c ${CP0}/print/wrappers.c)
    target_compile_definitions(furi_linux PRIVATE CP0_LINUX_FURI
        CP0_QUEUE_SPIN_US=${FILPPER_LINUX_QUEUE_SPIN_US})
    target_include_directories(furi_linux BEFORE PRIVATE ${LINUX_FURI}/notify)
    target_link_libraries(furi_linux PUBLIC filpper_options pthread)
    add_furi_tests(furi_linux "_linux")
    target_include_directories(furi_official_linux BEFORE PRIVATE ${LINUX_FURI}/notify)
    add_executable(furi_queue_linux tests/furi/queue.c)
    target_link_libraries(furi_queue_linux PRIVATE
        -Wl,--start-group furi_linux furi_test_hal -Wl,--end-group m)
    target_link_options(furi_queue_linux PRIVATE -Wl,--gc-sections)
    add_test(NAME furi_queue_linux COMMAND furi_queue_linux)
    set_tests_properties(furi_queue_linux PROPERTIES LABELS "furi" TIMEOUT 30)
endif()
