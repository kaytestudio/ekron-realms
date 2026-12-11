# Cross build for Windows 95/98/ME with the MinGW.org compiler from
# tools/docker/build_mingw98.sh (tools/docker/windows-98.Dockerfile):
#
#   cmake -S . -B build-windows-98 -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/i686-pc-mingw32.cmake
#
# The programs link msvcrt.dll and the ANSI Win32 API, with libgcc and
# libstdc++ linked in. Wine runs the tests when it is installed.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 4.10)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(EKRON_MINGW_TRIPLE i686-pc-mingw32)
set(EKRON_WINDOWS_98 ON CACHE BOOL "Build for Windows 95/98/ME" FORCE)

set(_ekron_mingw98_hints /opt/mingw98/bin)
find_program(EKRON_MINGW_CC NAMES ${EKRON_MINGW_TRIPLE}-gcc HINTS ${_ekron_mingw98_hints})
find_program(EKRON_MINGW_CXX NAMES ${EKRON_MINGW_TRIPLE}-g++ HINTS ${_ekron_mingw98_hints})
find_program(EKRON_MINGW_RC NAMES ${EKRON_MINGW_TRIPLE}-windres HINTS ${_ekron_mingw98_hints})
if(NOT EKRON_MINGW_CC OR NOT EKRON_MINGW_CXX)
    message(FATAL_ERROR "${EKRON_MINGW_TRIPLE}-gcc / -g++ not found (build it with tools/docker/build_mingw98.sh)")
endif()
set(CMAKE_C_COMPILER "${EKRON_MINGW_CC}")
set(CMAKE_CXX_COMPILER "${EKRON_MINGW_CXX}")
if(EKRON_MINGW_RC)
    set(CMAKE_RC_COMPILER "${EKRON_MINGW_RC}")
endif()

get_filename_component(_ekron_mingw98_root "${EKRON_MINGW_CC}" DIRECTORY)
get_filename_component(_ekron_mingw98_root "${_ekron_mingw98_root}" DIRECTORY)
set(CMAKE_FIND_ROOT_PATH "${_ekron_mingw98_root}/${EKRON_MINGW_TRIPLE}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)

# Windows 98 headers, no libgcc/libstdc++ DLLs to ship.
set(CMAKE_C_FLAGS_INIT "-D_WIN32_WINDOWS=0x0410 -DWINVER=0x0410")
set(CMAKE_CXX_FLAGS_INIT "-D_WIN32_WINDOWS=0x0410 -DWINVER=0x0410")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static-libgcc -static-libstdc++")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-static-libgcc -static-libstdc++")

find_program(EKRON_WINE NAMES wine)
if(EKRON_WINE)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${EKRON_WINE}")
endif()
