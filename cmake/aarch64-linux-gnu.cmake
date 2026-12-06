# Cross build for CardputerZero (aarch64 Linux) with the Ubuntu/Debian
# gcc-aarch64-linux-gnu toolchain. Target libraries (dbus-1, alsa) come from
# either a full target sysroot (-DCMAKE_SYSROOT=..., e.g. the CardputerZero
# BSP) or a directory holding the arm64 -dev packages unpacked with dpkg-deb
# (-DPOCKETRF_DEPS_ROOT=..., see packaging/fetch_arm64_deps.sh).
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_LIBRARY_ARCHITECTURE aarch64-linux-gnu)

set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)

if(CMAKE_SYSROOT)
    set(_root "${CMAKE_SYSROOT}")
    set(CMAKE_FIND_ROOT_PATH "${CMAKE_SYSROOT}")
elseif(POCKETRF_DEPS_ROOT)
    set(_root "${POCKETRF_DEPS_ROOT}")
    set(CMAKE_FIND_ROOT_PATH "/usr/aarch64-linux-gnu;${POCKETRF_DEPS_ROOT}")
    set(_libdir "${POCKETRF_DEPS_ROOT}/usr/lib/aarch64-linux-gnu")
    string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -L${_libdir} -Wl,-rpath-link,${_libdir} -Wl,--allow-shlib-undefined")
    # (only the direct -dev packages are unpacked, not their dependencies)
endif()
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

if(_root)
    set(ENV{PKG_CONFIG_SYSROOT_DIR} "${_root}")
    set(ENV{PKG_CONFIG_LIBDIR}
        "${_root}/usr/lib/aarch64-linux-gnu/pkgconfig:${_root}/usr/lib/pkgconfig:${_root}/usr/share/pkgconfig")
    set(ENV{PKG_CONFIG_PATH} "")
endif()
