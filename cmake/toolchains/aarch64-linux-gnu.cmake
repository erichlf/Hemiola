set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)

# Debian's bullseye cross packages already make the compiler search /usr/aarch64-linux-gnu.
# Setting CMAKE_SYSROOT to that path makes the linker look for usr/ inside it.
set(HEMIOLA_AARCH64_SYSROOT "/usr/aarch64-linux-gnu" CACHE PATH "aarch64 sysroot containing target libsystemd")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES HEMIOLA_AARCH64_SYSROOT)
set(CMAKE_FIND_ROOT_PATH ${HEMIOLA_AARCH64_SYSROOT})

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# pkg-config would otherwise read the host x86_64 libsystemd.pc and the cross
# link would fail with "cannot find -lsystemd". Point it only at the sysroot.
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${HEMIOLA_AARCH64_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR} "${HEMIOLA_AARCH64_SYSROOT}/usr/lib/aarch64-linux-gnu/pkgconfig:${HEMIOLA_AARCH64_SYSROOT}/usr/share/pkgconfig")

# The minimal sysroot has none of libsystemd's runtime dependencies (liblzma,
# libcap, ...); the target OS provides them, so do not reject them at link time.
set(CMAKE_EXE_LINKER_FLAGS_INIT "${CMAKE_EXE_LINKER_FLAGS_INIT} -Wl,--allow-shlib-undefined")
