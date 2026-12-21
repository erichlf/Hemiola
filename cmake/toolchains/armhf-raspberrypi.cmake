set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Debian's armhf cross compiler targets ARMv7; the original Pi Zero needs an
# ARMv6 sysroot from Raspbian Bullseye.
if(DEFINED ENV{HEMIOLA_ARMHF_SYSROOT} AND NOT "$ENV{HEMIOLA_ARMHF_SYSROOT}" STREQUAL "")
    set(HEMIOLA_ARMHF_SYSROOT "$ENV{HEMIOLA_ARMHF_SYSROOT}" CACHE PATH "Raspbian Bullseye ARMv6 sysroot")
else()
    set(HEMIOLA_ARMHF_SYSROOT "$ENV{HOME}/opt/raspbian-bullseye-armhf" CACHE PATH "Raspbian Bullseye ARMv6 sysroot")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES HEMIOLA_ARMHF_SYSROOT)

set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)

set(CMAKE_SYSROOT ${HEMIOLA_ARMHF_SYSROOT})
set(CMAKE_FIND_ROOT_PATH ${HEMIOLA_ARMHF_SYSROOT})

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# pkg-config would otherwise read the host x86_64 libsystemd.pc and the cross
# link would fail with "cannot find -lsystemd". Point it only at the sysroot.
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${HEMIOLA_ARMHF_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR} "${HEMIOLA_ARMHF_SYSROOT}/usr/lib/arm-linux-gnueabihf/pkgconfig:${HEMIOLA_ARMHF_SYSROOT}/usr/share/pkgconfig")

# The minimal sysroot has none of libsystemd's runtime dependencies (liblzma,
# libcap, ...); the target OS provides them, so do not reject them at link time.
set(CMAKE_EXE_LINKER_FLAGS_INIT "${CMAKE_EXE_LINKER_FLAGS_INIT} -Wl,--allow-shlib-undefined")

# Debian's armhf GCC defaults to Thumb, and Thumb-1 hard-float VFP fails on
# ARMv6, so force ARM mode. The -B and -isystem paths make the compiler link
# the sysroot's ARMv6 Scrt1.o, libgcc_s and libstdc++ instead of Debian's ARMv7
# cross copies.
set(HEMIOLA_ARMHF_FLAGS "-marm -march=armv6 -mtune=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard -B${HEMIOLA_ARMHF_SYSROOT}/usr/lib/gcc/arm-linux-gnueabihf/10/ -B${HEMIOLA_ARMHF_SYSROOT}/usr/lib/arm-linux-gnueabihf/ -isystem ${HEMIOLA_ARMHF_SYSROOT}/usr/include/arm-linux-gnueabihf -isystem ${HEMIOLA_ARMHF_SYSROOT}/usr/include")
set(CMAKE_C_FLAGS_INIT "${HEMIOLA_ARMHF_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${HEMIOLA_ARMHF_FLAGS}")

# ExternalProject configures pass -DCMAKE_CXX_FLAGS, which drops the *_INIT
# flags, so append the ARMv6 flags to the cache variables as well.
if(DEFINED CMAKE_C_FLAGS)
  if(NOT CMAKE_C_FLAGS MATCHES "-march=armv6")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${HEMIOLA_ARMHF_FLAGS}" CACHE STRING "" FORCE)
  endif()
else()
  set(CMAKE_C_FLAGS "$ENV{CFLAGS} ${HEMIOLA_ARMHF_FLAGS}" CACHE STRING "" FORCE)
endif()
if(DEFINED CMAKE_CXX_FLAGS)
  if(NOT CMAKE_CXX_FLAGS MATCHES "-march=armv6")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${HEMIOLA_ARMHF_FLAGS}" CACHE STRING "" FORCE)
  endif()
else()
  set(CMAKE_CXX_FLAGS "$ENV{CXXFLAGS} ${HEMIOLA_ARMHF_FLAGS}" CACHE STRING "" FORCE)
endif()
