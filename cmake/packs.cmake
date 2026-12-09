# App packs (packs/all-the-plugins) built as native plugins: one shared
# object per app or plugin, see scripts/gen_packs.py. Not part of "all":
# build them with the pocketrf_packs target (ninja -k 0 pocketrf_packs), then
# scripts/stage_packs.py checks each object against the firmware exports and
# copies the good ones to the install tree.
set(PACKS_GEN ${CMAKE_BINARY_DIR}/packs)
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_packs.py
        --upstream ${UP} --packs ${CMAKE_SOURCE_DIR}/packs/all-the-plugins
        --list ${CMAKE_SOURCE_DIR}/packs/apps.list --out ${PACKS_GEN}
    RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "gen_packs.py failed")
endif()
include(${PACKS_GEN}/packs.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/packs/apps.list ${CMAKE_SOURCE_DIR}/scripts/gen_packs.py)

add_custom_target(pocketrf_packs)
set(POCKETRF_PACK_MAP)
foreach(t ${POCKETRF_PACK_TARGETS})
    set(srcs ${PACK_${t}_SOURCES})
    set(gen_dir ${PACKS_GEN})
    if(PACK_${t}_ICONS)
        string(REPLACE "|" ";" parts "${PACK_${t}_ICONS}")
        list(GET parts 0 icon_src)
        list(GET parts 1 icon_name)
        list(GET PACK_${t}_INCLUDES 0 gen_dir)
        file(GLOB_RECURSE icon_files CONFIGURE_DEPENDS ${icon_src}/*.png ${icon_src}/*.bm ${icon_src}/*.txt)
        add_custom_command(
            OUTPUT ${gen_dir}/${icon_name}.c ${gen_dir}/${icon_name}.h
            COMMAND ${Python3_EXECUTABLE} ${ASSETS_PY} icons ${icon_src} ${gen_dir} --filename ${icon_name}
            WORKING_DIRECTORY ${UP}/scripts
            DEPENDS ${ASSETS_PY} ${icon_files}
            COMMENT "Icons ${t}")
        list(APPEND srcs ${gen_dir}/${icon_name}.c)
    endif()
    add_library(${t} MODULE EXCLUDE_FROM_ALL ${srcs})
    target_include_directories(${t} PRIVATE ${PACK_${t}_INCLUDES} ${GEN} ${POCKETRF_INCLUDES} ${POCKETRF_APP_INCLUDES})
    # FURI_NDEBUG like a release .fap: some apps keep furi_assert(false)
    # in code paths they reach (sokoban).
    target_compile_definitions(${t} PRIVATE
        MBEDTLS_CONFIG_FILE="mbedtls_cfg.h" MICROTAR_DISABLE_API_CHECKS PB_ENABLE_MALLOC _GNU_SOURCE
        FURI_NDEBUG ${PACK_${t}_DEFINES} POCKETRF_FAP_ABI="${POCKETRF_FAP_ABI}")
    # C++: the libc headers first, cp0_compat.h then turns malloc() and
    # printf() into the PocketRF versions like in C.
    target_compile_options(${t} PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdlib -include cstdio -include cstring>"
        "SHELL:-include ${CP0}/inc/cp0_compat.h"
        -fPIC -fno-strict-aliasing -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0
        -w -Werror=implicit-function-declaration -Werror=pointer-to-int-cast
        -Werror=incompatible-pointer-types -Werror=int-conversion
        $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
        ${PACK_${t}_CFLAGS})
    if(NOT POCKETRF_HAS_STRLCPY)
        target_compile_options(${t} PRIVATE "SHELL:-include bsd/string.h")
        target_link_libraries(${t} PRIVATE ${POCKETRF_BSD})
    endif()
    target_link_options(${t} PRIVATE -Wl,-Bsymbolic -Wl,--as-needed -Wl,-soname,${PACK_${t}_SONAME})
    set(parent_file "")
    if(PACK_${t}_PARENT AND TARGET ${PACK_${t}_PARENT})
        # the plugin calls into its app: DT_NEEDED on the loaded app
        target_link_libraries(${t} PRIVATE $<TARGET_FILE:${PACK_${t}_PARENT}>)
        add_dependencies(${t} ${PACK_${t}_PARENT})
        set(parent_file $<TARGET_FILE:${PACK_${t}_PARENT}>)
    endif()
    target_link_libraries(${t} PRIVATE m)
    set_target_properties(${t} PROPERTIES PREFIX "" SUFFIX ".${PACK_${t}_KIND}"
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/packs_out/${t})
    add_dependencies(${t} pocketrf_generated)
    add_dependencies(pocketrf_packs ${t})
    list(APPEND POCKETRF_PACK_MAP "${t}|$<TARGET_FILE:${t}>|${PACK_${t}_DEST}|${PACK_${t}_ASSETS}|${parent_file}")
endforeach()
add_dependencies(pocketrf_packs pocketrf)
string(REPLACE ";" "\n" pack_map "${POCKETRF_PACK_MAP}")
file(GENERATE OUTPUT ${CMAKE_BINARY_DIR}/packs_map.txt CONTENT "${pack_map}\n")
