cmake_minimum_required(VERSION 3.20)
project(FilpperApp C CXX)

# FilpperApp: Flipper Zero firmware apps on M5Stack CardputerZero (Linux userspace).
# Upstream Flipper firmware is pinned as the `upstream` submodule; CardputerZero
# changes live in targets/cp0 (Linux HAL), patches/ (small upstream fixes) and
# platform/ (display, keyboard, startup).

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_EXTENSIONS ON)
set(UP ${CMAKE_SOURCE_DIR}/upstream)
set(CP0 ${CMAKE_SOURCE_DIR}/targets/cp0)

option(FILPPER_DEBUG "Enable furi_assert and debug logging" ON)

if(NOT EXISTS ${UP}/furi/furi.h)
    message(FATAL_ERROR "upstream submodule missing: git submodule update --init upstream")
endif()

execute_process(COMMAND ${CMAKE_SOURCE_DIR}/scripts/apply_patches.sh RESULT_VARIABLE PATCH_RESULT)
if(NOT PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "failed to apply patches to upstream")
endif()

set(FILPPER_INCLUDES
    ${CP0}/inc
    ${CP0}/furi_hal
    ${UP}/targets/furi_hal_include
    ${UP}/targets/f7/ble_glue
    ${UP}/furi
    ${UP}
    ${UP}/lib
    ${UP}/lib/mlib
    ${UP}/lib/libusb_stm32/inc
    ${UP}/lib/FreeRTOS-Kernel/include
    ${CP0}/freertos_port
    ${CP0}/freertos_port/utils
    ${UP}/lib/FreeRTOS-glue
    ${UP}/applications/services
    ${UP}/applications/main
    ${UP}/applications
    ${UP}/lib/mbedtls/include
    ${UP}/lib/microtar/src
)

add_library(filpper_options INTERFACE)
target_include_directories(filpper_options INTERFACE ${FILPPER_INCLUDES})
target_compile_options(filpper_options INTERFACE
    "SHELL:-include ${CP0}/inc/cp0_compat.h"
    -Wall -Wno-unused-parameter -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
    -fno-strict-aliasing)
target_compile_definitions(filpper_options INTERFACE
    MBEDTLS_CONFIG_FILE="mbedtls_cfg.h" MICROTAR_DISABLE_API_CHECKS)
if(FILPPER_DEBUG)
    target_compile_definitions(filpper_options INTERFACE FURI_DEBUG)
else()
    target_compile_definitions(filpper_options INTERFACE FURI_NDEBUG)
endif()

# FreeRTOS kernel on the POSIX simulator port
set(K ${UP}/lib/FreeRTOS-Kernel)
add_library(freertos STATIC
    ${K}/tasks.c ${K}/queue.c ${K}/list.c ${K}/timers.c ${K}/event_groups.c ${K}/stream_buffer.c
    ${CP0}/freertos_port/port.c
    ${CP0}/freertos_port/utils/wait_for_event.c)
target_link_libraries(freertos PUBLIC filpper_options pthread)

# furi core (upstream, minus files replaced for Linux)
file(GLOB FURI_CORE_SRC ${UP}/furi/core/*.c)
list(FILTER FURI_CORE_SRC EXCLUDE REGEX "/(check|memmgr|memmgr_heap)\\.c$")
add_library(furi STATIC ${FURI_CORE_SRC} ${UP}/furi/furi.c ${CP0}/furi_override/check.c ${CP0}/furi_override/memmgr.c ${CP0}/furi_override/freertos_hooks.c)
target_link_libraries(furi PUBLIC freertos)

# Version info (lib/toolbox/version.c reads version.inc.h)
execute_process(COMMAND git -C ${CMAKE_SOURCE_DIR} rev-parse --short=8 HEAD
    OUTPUT_VARIABLE FILPPER_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT FILPPER_GIT_COMMIT)
    set(FILPPER_GIT_COMMIT "unknown")
endif()
string(TIMESTAMP FILPPER_BUILD_DATE "%d-%m-%Y")
set(FILPPER_VERSION "0.1.0")
configure_file(${CP0}/inc/version.inc.h.in ${CMAKE_BINARY_DIR}/generated/version.inc.h)
target_include_directories(filpper_options INTERFACE ${CMAKE_BINARY_DIR}/generated)

# CardputerZero furi_hal (Linux backends)
file(GLOB CP0_HAL_SRC ${CP0}/furi_hal/*.c)
add_library(cp0_hal STATIC ${CP0_HAL_SRC})
target_link_libraries(cp0_hal PUBLIC furi)

# Upstream support libraries (platform independent C)
file(GLOB_RECURSE FLIPPER_LIBS_SRC
    ${UP}/lib/toolbox/*.c
    ${UP}/lib/datetime/*.c
    ${UP}/lib/flipper_format/*.c
    ${UP}/lib/u8g2/*.c)
set(HS ${UP}/lib/heatshrink)
list(APPEND FLIPPER_LIBS_SRC ${HS}/heatshrink_encoder.c ${HS}/heatshrink_decoder.c)
list(FILTER FLIPPER_LIBS_SRC EXCLUDE REGEX "/toolbox/profiler\\.c$")  # Cortex-M DWT cycle counter
list(APPEND FLIPPER_LIBS_SRC ${UP}/lib/microtar/src/microtar.c)
foreach(f aes bignum bignum_core ecdsa ecp ecp_curves md md5 platform_util ripemd160 sha1 sha256 des)
    list(APPEND FLIPPER_LIBS_SRC ${UP}/lib/mbedtls/library/${f}.c)
endforeach()
add_library(flipper_libs STATIC ${FLIPPER_LIBS_SRC})
target_include_directories(flipper_libs PUBLIC ${HS})
target_link_libraries(flipper_libs PUBLIC furi)

enable_testing()
add_executable(furi_smoke tests/furi_smoke.c)
target_link_libraries(furi_smoke PRIVATE -Wl,--start-group freertos furi cp0_hal flipper_libs -Wl,--end-group)
add_test(NAME furi_smoke COMMAND furi_smoke)
