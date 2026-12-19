set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Ubuntu's armhf GCC targets ARMv7, so the original Pi Zero needs a real ARMv6
# toolchain. The default matches the README download location.
set(ARMHF_TOOLCHAIN_DIR "$ENV{HOME}/opt/x-tools/armv6-rpi-linux-gnueabihf" CACHE PATH "ARMv6 Raspberry Pi cross toolchain")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ARMHF_TOOLCHAIN_DIR)

set(CMAKE_C_COMPILER ${ARMHF_TOOLCHAIN_DIR}/bin/armv6-rpi-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER ${ARMHF_TOOLCHAIN_DIR}/bin/armv6-rpi-linux-gnueabihf-g++)

set(CMAKE_SYSROOT ${ARMHF_TOOLCHAIN_DIR}/armv6-rpi-linux-gnueabihf/sysroot)
set(CMAKE_FIND_ROOT_PATH ${CMAKE_SYSROOT})

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(HEMIOLA_ARMHF_FLAGS "-march=armv6 -mtune=arm1176jzf-s -mfpu=vfp -mfloat-abi=hard")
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
