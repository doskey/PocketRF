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

if(TARGET furi_linux)
    add_furi_tests(furi_linux "_linux")
    target_include_directories(furi_official_linux BEFORE PRIVATE ${LINUX_FURI}/notify)
    foreach(test queue lifecycle)
        set(target furi_${test}_linux)
        add_executable(${target} tests/furi/${test}.c)
        target_link_libraries(${target} PRIVATE
            -Wl,--start-group furi_linux furi_test_hal -Wl,--end-group m)
        target_link_options(${target} PRIVATE -Wl,--gc-sections)
        add_test(NAME ${target} COMMAND ${target})
        set_tests_properties(${target} PROPERTIES LABELS "furi" TIMEOUT 30)
    endforeach()
endif()
