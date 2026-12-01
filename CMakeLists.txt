cmake_minimum_required(VERSION 3.20)
project(FilpperApp C CXX)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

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
    ${UP}/lib/u8g2
    ${UP}/lib/datetime
    ${UP}/lib/toolbox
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
    -Wall -Wno-format -Wno-unused-parameter -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
    -fno-strict-aliasing -ffunction-sections -fdata-sections -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0)
target_compile_definitions(filpper_options INTERFACE
    MBEDTLS_CONFIG_FILE="mbedtls_cfg.h" MICROTAR_DISABLE_API_CHECKS _GNU_SOURCE)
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
add_library(furi STATIC ${FURI_CORE_SRC} ${UP}/furi/furi.c ${CP0}/furi_override/check.c ${CP0}/furi_override/memmgr.c ${CP0}/furi_override/freertos_hooks.c
    ${CP0}/print/printf_tiny.c ${CP0}/print/wrappers.c)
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

# Protobuf (RPC) version, upstream takes it from the protobuf repo's git tag;
# the newest "## [X.Y]" heading of its Changelog is the same number.
file(STRINGS ${UP}/assets/protobuf/Changelog PROTO_HEADINGS REGEX "^## \\[[0-9]+\\.[0-9]+\\]")
list(GET PROTO_HEADINGS 0 PROTO_HEAD)
string(REGEX MATCH "([0-9]+)\\.([0-9]+)" _ ${PROTO_HEAD})
file(WRITE ${CMAKE_BINARY_DIR}/generated/protobuf_version.h
    "#pragma once\n#define PROTOBUF_MAJOR_VERSION ${CMAKE_MATCH_1}\n#define PROTOBUF_MINOR_VERSION ${CMAKE_MATCH_2}\n")
target_include_directories(filpper_options INTERFACE ${CMAKE_BINARY_DIR}/generated)

# CardputerZero furi_hal (Linux backends)
file(GLOB CP0_HAL_SRC ${CP0}/furi_hal/*.c)
add_library(cp0_hal STATIC ${CP0_HAL_SRC})
target_link_libraries(cp0_hal PUBLIC furi)
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(ALSA QUIET alsa)
endif()
option(FILPPER_WITH_ALSA "Play the Flipper speaker through ALSA" ON)
if(FILPPER_WITH_ALSA AND ALSA_FOUND)
    target_compile_definitions(cp0_hal PRIVATE FILPPER_HAVE_ALSA)
    target_include_directories(cp0_hal PRIVATE ${ALSA_INCLUDE_DIRS})
    target_link_libraries(cp0_hal PUBLIC ${ALSA_LIBRARIES})
endif()
target_link_libraries(cp0_hal PUBLIC m pthread)

# Upstream support libraries (platform independent C)
file(GLOB_RECURSE FLIPPER_LIBS_SRC
    ${UP}/lib/toolbox/*.c
    ${UP}/lib/datetime/*.c
    ${UP}/lib/flipper_format/*.c
    ${UP}/lib/u8g2/*.c)
set(HS ${UP}/lib/heatshrink)
list(APPEND FLIPPER_LIBS_SRC ${HS}/heatshrink_encoder.c ${HS}/heatshrink_decoder.c)
list(FILTER FLIPPER_LIBS_SRC EXCLUDE REGEX "/toolbox/profiler\\.c$|/u8g2/u8g2_glue\\.c$")  # Cortex-M DWT cycle counter
list(APPEND FLIPPER_LIBS_SRC ${UP}/lib/microtar/src/microtar.c)
foreach(f aes bignum bignum_core ecdsa ecp ecp_curves md md5 platform_util ripemd160 sha1 sha256 des)
    list(APPEND FLIPPER_LIBS_SRC ${UP}/lib/mbedtls/library/${f}.c)
endforeach()
add_library(flipper_libs STATIC ${FLIPPER_LIBS_SRC})
target_include_directories(flipper_libs PUBLIC ${HS})
target_link_libraries(flipper_libs PUBLIC furi)

# ---------------------------------------------------------------------------
# Applications: registry + sources generated from upstream application.fam files
set(FILPPER_APPS "basic_services,main_apps,system_apps,settings_apps" CACHE STRING
    "Comma separated Flipper app ids/packages to build in")
set(FILPPER_SKIP_APPS "lfrfid,updater_app,updater_start" CACHE STRING
    "App ids left out (no hardware / not applicable on CardputerZero)")
set(GEN ${CMAKE_BINARY_DIR}/generated)
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_apps.py
        --upstream ${UP} --appdir ${UP}/applications
        "--apps=${FILPPER_APPS}" "--skip=${FILPPER_SKIP_APPS}" --out ${GEN}
    RESULT_VARIABLE GEN_RESULT)
if(NOT GEN_RESULT EQUAL 0)
    message(FATAL_ERROR "gen_apps.py failed")
endif()
include(${GEN}/apps.cmake)

# Icons: firmware icon set, per-app icon bundles and menu icons of former .fap apps
set(ASSETS_PY ${UP}/scripts/assets.py)
function(filpper_icon_bundle src_dir name)
    add_custom_command(
        OUTPUT ${GEN}/${name}.c ${GEN}/${name}.h
        COMMAND ${Python3_EXECUTABLE} ${ASSETS_PY} icons ${src_dir} ${GEN} --filename ${name}
        WORKING_DIRECTORY ${UP}/scripts
        DEPENDS ${ASSETS_PY}
        COMMENT "Icons ${name}")
    set_property(GLOBAL APPEND PROPERTY FILPPER_ICON_SOURCES ${GEN}/${name}.c)
endfunction()
filpper_icon_bundle(${UP}/assets/icons assets_icons)
foreach(bundle ${FILPPER_APP_ICON_BUNDLES})
    string(REPLACE "|" ";" parts ${bundle})
    list(GET parts 0 src)
    list(GET parts 1 name)
    filpper_icon_bundle(${src} ${name})
endforeach()
file(REMOVE_RECURSE ${GEN}/fap_icons_src)
file(MAKE_DIRECTORY ${GEN}/fap_icons_src)
foreach(icon ${FILPPER_FAP_ICONS})
    string(REPLACE "|" ";" parts ${icon})
    list(GET parts 0 png)
    list(GET parts 1 name)
    configure_file(${png} ${GEN}/fap_icons_src/${name}.png COPYONLY)
endforeach()
filpper_icon_bundle(${GEN}/fap_icons_src fap_icons)
get_property(FILPPER_ICON_SOURCES GLOBAL PROPERTY FILPPER_ICON_SOURCES)

# Platform: display/keyboard backends and startup
set(PLATFORM_SRC
    ${CMAKE_SOURCE_DIR}/platform/cp0_io.c
    ${CMAKE_SOURCE_DIR}/platform/backend_fbdev.c
    ${CMAKE_SOURCE_DIR}/platform/backend_sdl.c
    ${CMAKE_SOURCE_DIR}/platform/backend_headless.c
    ${CMAKE_SOURCE_DIR}/platform/u8g2_glue_cp0.c)

# Sources replaced or not applicable on Linux (fap loading is replaced by built-in apps)
list(FILTER FILPPER_APP_SOURCES EXCLUDE REGEX "/firmware_api/|/storage/storages/storage_ext\\.c$")
file(GLOB APP_COMPAT_SRC ${CMAKE_SOURCE_DIR}/targets/cp0/app_compat/*.c)
add_executable(filpper
    ${CMAKE_SOURCE_DIR}/platform/main.c
    ${UP}/furi/flipper.c
    ${GEN}/applications.c
    ${FILPPER_ICON_SOURCES}
    ${PLATFORM_SRC}
    ${APP_COMPAT_SRC}
    ${FILPPER_APP_SOURCES})
target_include_directories(filpper PRIVATE ${GEN} ${CMAKE_SOURCE_DIR}/platform ${FILPPER_APP_INCLUDES})
target_compile_definitions(filpper PRIVATE ${FILPPER_APP_DEFINES})
target_link_libraries(filpper PRIVATE -Wl,--start-group freertos furi cp0_hal flipper_libs -Wl,--end-group m -Wl,--gc-sections)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(SDL2 QUIET sdl2)
endif()
if(SDL2_FOUND)
    target_compile_definitions(filpper PRIVATE FILPPER_HAVE_SDL)
    target_include_directories(filpper PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(filpper PRIVATE ${SDL2_LIBRARIES})
endif()
install(TARGETS filpper RUNTIME DESTINATION bin)

enable_testing()
add_executable(furi_smoke tests/furi_smoke.c)
target_link_libraries(furi_smoke PRIVATE -Wl,--start-group freertos furi cp0_hal flipper_libs -Wl,--end-group)
add_test(NAME furi_smoke COMMAND furi_smoke)
