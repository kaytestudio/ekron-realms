# Cross build for 32-bit Windows (Windows XP SP3, Vista and later) with
# MinGW-w64 on Linux, as in tools/docker/windows-x86.Dockerfile:
#
#   cmake -S . -B build-windows-x86 -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/i686-w64-mingw32.cmake \
#     -DSDL2_DIR=/opt/SDL2/i686-w64-mingw32/lib/cmake/SDL2
#
# Debian and Ubuntu ship two thread models of the compiler. The posix one
# (winpthreads) is used when it is there: its std::thread and std::mutex
# work on Windows XP, while GCC 13's win32 model needs Vista's condition
# variables. Tests run under Wine (CMAKE_CROSSCOMPILING_EMULATOR) when it is
# installed. Free Pascal parts build with the i386-win32 cross compiler
# (FPC_TARGET_FLAGS in cmake/FindFPC.cmake).

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(EKRON_MINGW_TRIPLE i686-w64-mingw32)

find_program(EKRON_MINGW_CC NAMES ${EKRON_MINGW_TRIPLE}-gcc-posix ${EKRON_MINGW_TRIPLE}-gcc)
find_program(EKRON_MINGW_CXX NAMES ${EKRON_MINGW_TRIPLE}-g++-posix ${EKRON_MINGW_TRIPLE}-g++)
find_program(EKRON_MINGW_RC NAMES ${EKRON_MINGW_TRIPLE}-windres)
if(NOT EKRON_MINGW_CC OR NOT EKRON_MINGW_CXX)
    message(FATAL_ERROR "${EKRON_MINGW_TRIPLE}-gcc / -g++ not found (Debian/Ubuntu: apt-get install g++-mingw-w64-i686-posix)")
endif()
set(CMAKE_C_COMPILER "${EKRON_MINGW_CC}")
set(CMAKE_CXX_COMPILER "${EKRON_MINGW_CXX}")
if(EKRON_MINGW_RC)
    set(CMAKE_RC_COMPILER "${EKRON_MINGW_RC}")
endif()

# Headers and libraries come from the MinGW-w64 sysroot and from the
# folders given with SDL2_DIR / CMAKE_PREFIX_PATH; programs (fpc, python3)
# from the build machine.
set(CMAKE_FIND_ROOT_PATH "/usr/${EKRON_MINGW_TRIPLE}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)

find_program(EKRON_WINE NAMES wine)
if(EKRON_WINE)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${EKRON_WINE}")
endif()
