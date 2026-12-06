cmake_minimum_required(VERSION 3.20)
project(FilpperApp C CXX)

# Upstream code relies on -Og/-O2 constant folding (e.g. strlen() of a literal
# in a static initializer), so never build at -O0.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_C_FLAGS_DEBUG "-Og -g")
set(CMAKE_CXX_FLAGS_DEBUG "-Og -g")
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
option(FILPPER_FURI_ONLY "Build only Furi and its host tests (no devices or app assets)" OFF)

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
    ${CP0}/ble
    ${UP}/targets/f7/ble_glue
    ${UP}/lib/stm32wb_copro/wpan
    ${UP}/lib/stm32wb_copro/wpan/ble
    ${UP}/lib/stm32wb_copro/wpan/ble/core
    ${UP}/lib/stm32wb_copro/wpan/ble/core/auto
    ${UP}/lib/stm32wb_copro/wpan/interface/patterns/ble_thread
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
    ${UP}/lib/flipper_format
    ${UP}/lib/one_wire
    ${UP}/lib/ibutton
    ${UP}/lib/lfrfid
    ${UP}/lib/infrared/encoder_decoder
    ${UP}/lib/infrared/worker
    ${UP}/lib/infrared/signal
    ${UP}/lib/subghz
    ${UP}/lib/nfc
    ${UP}/lib/digital_signal
    ${UP}/lib/pulse_reader
    ${UP}/lib/signal_reader
    ${UP}/lib/music_worker
    ${UP}/lib/mjs
    ${UP}/lib/nanopb
    ${UP}/lib/bit_lib
    ${UP}/lib/ble_profile
    ${UP}/lib/drivers
    ${UP}/lib/ieee754_parse_wrap
    ${UP}/lib/flipper_application
)

add_library(filpper_options INTERFACE)
target_include_directories(filpper_options INTERFACE ${FILPPER_INCLUDES})
target_compile_options(filpper_options INTERFACE
    "SHELL:-include ${CP0}/inc/cp0_compat.h"
    -Wall -Wno-format -Wno-unused-parameter -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
    -fno-strict-aliasing -ffunction-sections -fdata-sections -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0)
target_compile_definitions(filpper_options INTERFACE
    MBEDTLS_CONFIG_FILE="mbedtls_cfg.h" MICROTAR_DISABLE_API_CHECKS PB_ENABLE_MALLOC _GNU_SOURCE)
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

option(FILPPER_TEST_LINUX_FURI "Build the Linux Furi core tests alongside FreeRTOS" OFF)
option(FILPPER_APP_LINUX_FURI "Use Linux native Furi in the full filpper application" OFF)
option(FILPPER_C0_INTEROP "Build the native C0 public-tag and receive-only diagnostics" OFF)
if(FILPPER_C0_INTEROP AND (NOT FILPPER_APP_LINUX_FURI OR FILPPER_FURI_ONLY))
    message(FATAL_ERROR "C0 interop requires the Linux application build")
endif()
if(FILPPER_TEST_LINUX_FURI OR FILPPER_APP_LINUX_FURI)
    include(cmake/furi_linux.cmake)
endif()

enable_testing()
include(cmake/furi_tests.cmake)
if(FILPPER_FURI_ONLY)
    return()
endif()

if(FILPPER_APP_LINUX_FURI)
    set(APP_RUNTIME furi_linux)
else()
    set(APP_RUNTIME furi freertos)
endif()
message(STATUS "filpper runtime: ${APP_RUNTIME}")

# F0 uses strlcpy/strlcat. Older glibc hosts (including Debian 12)
# provide these through libbsd.
include(CheckFunctionExists)
check_function_exists(strlcpy FILPPER_HAS_STRLCPY)
if(NOT FILPPER_HAS_STRLCPY)
    find_library(FILPPER_BSD bsd REQUIRED)
    target_compile_options(filpper_options INTERFACE "SHELL:-include bsd/string.h")
    target_link_libraries(filpper_options INTERFACE ${FILPPER_BSD})
endif()

# Version info (lib/toolbox/version.c reads version.inc.h)
execute_process(COMMAND git -C ${CMAKE_SOURCE_DIR} rev-parse --short=8 HEAD
    OUTPUT_VARIABLE FILPPER_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT FILPPER_GIT_COMMIT)
    set(FILPPER_GIT_COMMIT "unknown")
endif()
execute_process(COMMAND git -C ${CMAKE_SOURCE_DIR} symbolic-ref --short -q HEAD
    OUTPUT_VARIABLE FILPPER_GIT_BRANCH OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT FILPPER_GIT_BRANCH)
    set(FILPPER_GIT_BRANCH "unknown")
endif()
string(REPLACE "\"" "\\\"" FILPPER_GIT_BRANCH "${FILPPER_GIT_BRANCH}")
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
target_link_libraries(cp0_hal PUBLIC ${APP_RUNTIME})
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

# Bluetooth LE: upstream services/profiles on the BlueZ backend
set(BG ${UP}/targets/f7/ble_glue)
file(GLOB CP0_BLE_SRC ${CP0}/ble/*.c)
add_library(cp0_ble STATIC ${CP0_BLE_SRC}
    ${BG}/furi_ble/event_dispatcher.c
    ${BG}/services/battery_service.c
    ${BG}/services/dev_info_service.c
    ${BG}/services/serial_service.c
    ${BG}/profiles/serial_profile.c)
target_link_libraries(cp0_ble PUBLIC ${APP_RUNTIME})
if(PKG_CONFIG_FOUND)
    pkg_check_modules(DBUS REQUIRED dbus-1)
endif()
target_include_directories(cp0_ble PRIVATE ${DBUS_INCLUDE_DIRS})
target_link_libraries(cp0_ble PUBLIC ${DBUS_LIBRARIES})

# Upstream library files that are replaced by CardputerZero code
set(FILPPER_LIB_EXCLUDE "/ieee754_parse_wrap/|/digital_signal/digital_sequence\\.c$|/pulse_reader/pulse_reader\\.c$|/signal_reader/signal_reader\\.c$")
set(GEN ${CMAKE_BINARY_DIR}/generated)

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
# Protocol libraries (NFC, Sub-GHz, IR, iButton, JS...) and RPC protobufs
file(GLOB_RECURSE FLIPPER_PROTO_LIBS_SRC
    ${UP}/lib/one_wire/*.c
    ${UP}/lib/ibutton/*.c
    ${UP}/lib/lfrfid/*.c
    ${UP}/lib/infrared/*.c
    ${UP}/lib/subghz/*.c
    ${UP}/lib/nfc/*.c
    ${UP}/lib/digital_signal/*.c
    ${UP}/lib/pulse_reader/*.c
    ${UP}/lib/signal_reader/*.c
    ${UP}/lib/music_worker/*.c
    ${UP}/lib/mjs/*.c
    ${UP}/lib/bit_lib/*.c
    ${UP}/lib/ble_profile/*.c
    ${UP}/lib/drivers/*.c
    ${UP}/lib/flipper_application/plugins/*.c)
list(APPEND FLIPPER_PROTO_LIBS_SRC ${UP}/lib/update_util/int_backup.c)
file(GLOB NANOPB_SRC ${UP}/lib/nanopb/pb_*.c)
list(APPEND FLIPPER_PROTO_LIBS_SRC ${NANOPB_SRC})
# Replaced by CardputerZero code under targets/cp0
list(FILTER FLIPPER_PROTO_LIBS_SRC EXCLUDE REGEX "${FILPPER_LIB_EXCLUDE}")
if(FILPPER_C0_INTEROP)
    list(FILTER FLIPPER_PROTO_LIBS_SRC EXCLUDE REGEX
        "/lib/(mjs|ibutton|one_wire|subghz|nfc/protocols)/")
    file(GLOB TYPE_A_SRC ${UP}/lib/nfc/protocols/iso14443_3a/*.c
        ${UP}/lib/nfc/protocols/mf_ultralight/mf_ultralight_listener*.c)
    list(APPEND FLIPPER_PROTO_LIBS_SRC ${TYPE_A_SRC}
        ${UP}/lib/nfc/protocols/mf_ultralight/mf_ultralight.c
        ${UP}/lib/nfc/protocols/nfc_protocol.c
        ${UP}/lib/subghz/devices/cc1101_configs.c)
endif()

find_program(PROTOC protoc REQUIRED)
file(GLOB PROTO_FILES ${UP}/assets/protobuf/*.proto)
set(PROTO_GEN_SRC)
foreach(proto ${PROTO_FILES})
    get_filename_component(name ${proto} NAME_WE)
    list(APPEND PROTO_GEN_SRC ${GEN}/${name}.pb.c)
endforeach()
add_custom_command(
    OUTPUT ${PROTO_GEN_SRC}
    COMMAND ${Python3_EXECUTABLE} ${UP}/lib/nanopb/generator/nanopb_generator.py -q
        -I${UP}/assets/protobuf -D${GEN} ${PROTO_FILES}
    DEPENDS ${PROTO_FILES}
    COMMENT "nanopb: RPC protobufs")
list(APPEND FLIPPER_PROTO_LIBS_SRC ${PROTO_GEN_SRC})

add_library(flipper_libs STATIC ${FLIPPER_LIBS_SRC} ${FLIPPER_PROTO_LIBS_SRC})
target_include_directories(flipper_libs PUBLIC ${HS})
target_link_libraries(flipper_libs PUBLIC ${APP_RUNTIME})

# ---------------------------------------------------------------------------
# Applications: registry + sources generated from upstream application.fam files
set(FILPPER_APPS "basic_services,main_apps,system_apps,settings_apps,hid_usb,hid_ble,snake_game" CACHE STRING
    "Comma separated Flipper app ids/packages to build in")
set(FILPPER_SKIP_APPS "updater_app,updater_start,radio_device_cc1101_ext" CACHE STRING
    "App ids without a Linux implementation (STM32 flash updater, STM32 DMA external CC1101)")
set(APP_EXTRA_ARGS)
set(API_SYMBOLS ${UP}/targets/f7/api_symbols.csv)
if(FILPPER_C0_INTEROP)
    set(FILPPER_APPS "desktop,loader,archive,cli_vcp,power,dialogs,settings_apps,c0_nfc,c0_meter")
    set(FILPPER_SKIP_APPS "updater_app,updater_start")
    set(APP_EXTRA_ARGS --appdir ${CP0}/interop --no-plugins)
    set(API_SYMBOLS /dev/null)
endif()
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_apps.py
        --upstream ${UP} --appdir ${UP}/applications ${APP_EXTRA_ARGS}
        "--apps=${FILPPER_APPS}" "--skip=${FILPPER_SKIP_APPS}" --out ${GEN}
    RESULT_VARIABLE GEN_RESULT)
if(NOT GEN_RESULT EQUAL 0)
    message(FATAL_ERROR "gen_apps.py failed")
endif()
include(${GEN}/apps.cmake)

# Icons: firmware icon set, per-app icon bundles and menu icons of former .fap apps
set(ASSETS_PY ${UP}/scripts/assets.py)
function(filpper_icon_bundle src_dir name)
    set(isolated ${ARGN})
    file(GLOB_RECURSE icon_files CONFIGURE_DEPENDS ${src_dir}/*.png ${src_dir}/*.bm ${src_dir}/*.txt)
    add_custom_command(
        OUTPUT ${GEN}/${name}.c ${GEN}/${name}.h
        COMMAND ${Python3_EXECUTABLE} ${ASSETS_PY} icons ${src_dir} ${GEN} --filename ${name}
        WORKING_DIRECTORY ${UP}/scripts
        DEPENDS ${ASSETS_PY} ${icon_files}
        COMMENT "Icons ${name}")
    if(NOT isolated)
        set_property(GLOBAL APPEND PROPERTY FILPPER_ICON_SOURCES ${GEN}/${name}.c)
    endif()
endfunction()
filpper_icon_bundle(${UP}/assets/icons assets_icons)
foreach(bundle ${FILPPER_APP_ICON_BUNDLES})
    string(REPLACE "|" ";" parts ${bundle})
    list(GET parts 0 src)
    list(GET parts 1 name)
    list(LENGTH parts nparts)
    if(nparts GREATER 2)
        filpper_icon_bundle(${src} ${name} isolated)
    else()
        filpper_icon_bundle(${src} ${name})
    endif()
endforeach()
file(REMOVE_RECURSE ${GEN}/fap_icons_src)
file(MAKE_DIRECTORY ${GEN}/fap_icons_src)
foreach(icon ${FILPPER_FAP_ICONS})
    string(REPLACE "|" ";" parts ${icon})
    list(GET parts 0 png)
    list(GET parts 1 name)
    # main menu icons are animations: one frame at 1 fps
    configure_file(${png} ${GEN}/fap_icons_src/${name}/frame_01.png COPYONLY)
    file(WRITE ${GEN}/fap_icons_src/${name}/frame_rate "1")
endforeach()
filpper_icon_bundle(${GEN}/fap_icons_src fap_icons)
get_property(FILPPER_ICON_SOURCES GLOBAL PROPERTY FILPPER_ICON_SOURCES)

# Dolphin animations compiled into the binary (internal + blocking)
set(DOLPHIN_SRC)
foreach(kind internal blocking)
    file(GLOB_RECURSE _dolphin_files ${UP}/assets/dolphin/${kind}/*)
    add_custom_command(
        OUTPUT ${GEN}/assets_dolphin_${kind}.c ${GEN}/assets_dolphin_${kind}.h
        COMMAND ${Python3_EXECUTABLE} ${ASSETS_PY} dolphin -s dolphin_${kind}
            ${UP}/assets/dolphin/${kind} ${GEN}
        WORKING_DIRECTORY ${UP}/scripts
        DEPENDS ${_dolphin_files}
        COMMENT "Dolphin ${kind} animations")
    list(APPEND DOLPHIN_SRC ${GEN}/assets_dolphin_${kind}.c)
endforeach()

# SD card resources (app resources + external animations), copied into the
# user's /ext on first start. Installed to share/filpperapp/resources.
set(FILPPER_RES_DIR ${CMAKE_BINARY_DIR}/resources)
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/resources.stamp
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/make_resources.py
        --upstream ${UP} --out ${FILPPER_RES_DIR} --stamp ${CMAKE_BINARY_DIR}/resources.stamp
        ${FILPPER_APP_RESOURCES}
    DEPENDS ${CMAKE_SOURCE_DIR}/scripts/make_resources.py
    COMMENT "SD card resources")
# JS FFI symbol table (firmware API allow-list)
add_custom_command(
    OUTPUT ${GEN}/api_table.c
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_api_table.py
        ${API_SYMBOLS} ${GEN}/api_table.c
    DEPENDS ${CMAKE_SOURCE_DIR}/scripts/gen_api_table.py ${API_SYMBOLS}
    COMMENT "JS FFI symbol table")
list(APPEND DOLPHIN_SRC ${GEN}/api_table.c)
add_custom_target(filpper_generated DEPENDS ${FILPPER_ICON_SOURCES} ${DOLPHIN_SRC} ${PROTO_GEN_SRC})
add_custom_target(filpper_resources ALL DEPENDS ${CMAKE_BINARY_DIR}/resources.stamp)
install(DIRECTORY ${FILPPER_RES_DIR}/ DESTINATION share/filpperapp/resources)

# Platform: display/keyboard backends and startup
set(PLATFORM_SRC
    ${CMAKE_SOURCE_DIR}/platform/cp0_io.c
    ${CMAKE_SOURCE_DIR}/platform/backend_fbdev.c
    ${CMAKE_SOURCE_DIR}/platform/cp0_drm.c
    ${CMAKE_SOURCE_DIR}/platform/backend_sdl.c
    ${CMAKE_SOURCE_DIR}/platform/backend_headless.c
    ${CMAKE_SOURCE_DIR}/platform/u8g2_glue_cp0.c)

# Sources replaced or not applicable on Linux (fap loading is replaced by built-in apps)
list(FILTER FILPPER_APP_SOURCES EXCLUDE REGEX "/firmware_api/|/storage/storages/storage_ext\\.c$|/bt/bt_cli\\.c$")
file(GLOB APP_COMPAT_SRC ${CMAKE_SOURCE_DIR}/targets/cp0/app_compat/*.c)

# Built-in plugins: one relocatable object per plugin with only its entry
# point (and api_table exports) left global, like a separate .fal ELF.
set(FILPPER_PLUGIN_OBJECTS)
foreach(entry ${FILPPER_PLUGINS})
    string(REPLACE "|" ";" parts ${entry})
    list(GET parts 0 plugin)
    list(GET parts 1 entry)
    list(GET parts 2 keep)
    string(REPLACE "," ";" keep ${keep})
    set(keep_args)
    foreach(sym ${keep})
        list(APPEND keep_args --keep-global-symbol=${sym})
    endforeach()
    add_library(plugin_${plugin} OBJECT ${FILPPER_PLUGIN_${plugin}_SOURCES})
    target_link_libraries(plugin_${plugin} PRIVATE filpper_options)
    target_include_directories(plugin_${plugin} PRIVATE ${GEN} ${FILPPER_APP_INCLUDES})
    target_compile_definitions(plugin_${plugin} PRIVATE ${FILPPER_APP_DEFINES} ${FILPPER_PLUGIN_${plugin}_DEFINES})
    add_dependencies(plugin_${plugin} filpper_generated)
    set(obj ${CMAKE_BINARY_DIR}/plugins/${plugin}.o)
    add_custom_command(
        OUTPUT ${obj}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/plugins
        COMMAND ${CMAKE_LINKER} -r -o ${obj} $<TARGET_OBJECTS:plugin_${plugin}>
        COMMAND ${CMAKE_OBJCOPY} --redefine-sym ${entry}=cp0_plugin_${plugin}_ep ${obj}
        COMMAND ${CMAKE_OBJCOPY} ${keep_args} ${obj}
        DEPENDS $<TARGET_OBJECTS:plugin_${plugin}>
        COMMAND_EXPAND_LISTS
        COMMENT "Plugin ${plugin}")
    list(APPEND FILPPER_PLUGIN_OBJECTS ${obj})
endforeach()
set_source_files_properties(${FILPPER_PLUGIN_OBJECTS} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
add_executable(filpper
    ${CMAKE_SOURCE_DIR}/platform/main.c
    ${UP}/furi/flipper.c
    ${GEN}/applications.c
    ${FILPPER_ICON_SOURCES}
    ${DOLPHIN_SRC}
    ${PLATFORM_SRC}
    ${APP_COMPAT_SRC}
    ${FILPPER_APP_SOURCES}
    ${FILPPER_PLUGIN_OBJECTS})
target_include_directories(filpper PRIVATE ${GEN} ${CMAKE_SOURCE_DIR}/platform ${FILPPER_APP_INCLUDES})
target_compile_definitions(filpper PRIVATE ${FILPPER_APP_DEFINES}
    FILPPER_RESOURCES_DIR="${CMAKE_INSTALL_PREFIX}/share/filpperapp/resources")
target_link_libraries(filpper PRIVATE -Wl,--start-group ${APP_RUNTIME} cp0_hal cp0_ble flipper_libs -Wl,--end-group m -Wl,--gc-sections)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(SDL2 QUIET sdl2)
endif()
if(SDL2_FOUND)
    target_compile_definitions(filpper PRIVATE FILPPER_HAVE_SDL)
    target_include_directories(filpper PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(filpper PRIVATE ${SDL2_LIBRARIES})
endif()
install(TARGETS filpper RUNTIME DESTINATION bin)

# Exercise the same executable and resources that ship with the app.
add_dependencies(filpper filpper_resources)
set(DESKTOP_TEST_ARGS)
if(FILPPER_C0_INTEROP)
    set(DESKTOP_TEST_ARGS --lcd-first)
endif()
add_test(NAME app_desktop COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_SOURCE_DIR}/tests/desktop.py $<TARGET_FILE:filpper> ${FILPPER_RES_DIR}
    $<IF:$<BOOL:${FILPPER_APP_LINUX_FURI}>,Linux,FreeRTOS> ${DESKTOP_TEST_ARGS})
set_tests_properties(app_desktop PROPERTIES LABELS "app" TIMEOUT 60)

# BLE: bluez_mock stands in for bluetoothd on a private bus (tests/ble/run.sh)
add_executable(bluez_mock tests/bluez_mock.c)
target_include_directories(bluez_mock PRIVATE ${DBUS_INCLUDE_DIRS})
target_link_libraries(bluez_mock PRIVATE ${DBUS_LIBRARIES})
find_program(DBUS_DAEMON dbus-daemon)
if(DBUS_DAEMON AND NOT FILPPER_C0_INTEROP)
    add_test(NAME ble_mock COMMAND ${CMAKE_SOURCE_DIR}/tests/ble/run.sh ${CMAKE_BINARY_DIR})
    set_tests_properties(ble_mock PROPERTIES LABELS "app" TIMEOUT 45)
endif()
