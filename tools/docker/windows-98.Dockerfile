# -----------------------------------------------------------------------------
# Tools for Ekron Realms on Windows 95/98/ME (32-bit), cross-built on
# Ubuntu 24.04, with programs run under 32-bit Wine set to Windows 98.
#
#   docker compose run --rm windows-98
#
# or without compose:
#
#   docker build --platform linux/amd64 -t ekron-windows-98 \
#     -f tools/docker/windows-98.Dockerfile tools/docker
#   docker run --rm --platform linux/amd64 -v "$PWD:/src" ekron-windows-98
#
#   GCC 9.5 i686-pc-mingw32       C and C++ with the MinGW.org runtime
#   (MinGW.org WSL 5.4.2)         (msvcrt.dll, ANSI Win32), built from source
#                                 by build_mingw98.sh; MinGW-w64 needs XP
#   SDL 1.2 (build_sdl12.sh)      SDL.dll; SDL 2 needs XP
#   Free Pascal 3.2.2 i386-win32  the Pascal parts, RTL patched for 9x
#   Wine (32-bit, "Windows 98")   to run the programs
#
# Building GCC takes a while (about half an hour on four cores); CI keeps
# the image in its cache.
# -----------------------------------------------------------------------------
FROM ubuntu:24.04

ARG FPC_VERSION=3.2.2

ENV DEBIAN_FRONTEND=noninteractive
RUN dpkg --add-architecture i386 && \
    apt-get update && \
    apt-get install -y --no-install-recommends \
        ca-certificates curl xz-utils make cmake ninja-build python3 zip unzip \
        gcc g++ gawk autoconf automake libgmp-dev libmpfr-dev libmpc-dev texinfo bison flex \
        fpc binutils-mingw-w64-i686 \
        wine wine32:i386 && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

# GCC for Windows 9x.
COPY build_mingw98.sh /tmp/
RUN sh /tmp/build_mingw98.sh && rm /tmp/build_mingw98.sh
ENV PATH=/opt/mingw98/bin:$PATH

# SDL 1.2.
COPY build_sdl12.sh /tmp/
RUN sh /tmp/build_sdl12.sh && rm /tmp/build_sdl12.sh
ENV SDLDIR=/opt/sdl12

# Free Pascal i386-win32 cross compiler (ppcross386) and its RTL, patched
# for 9x (patch_fpc_win98.py) and built with SUPPORT_WIN95.
COPY build_fpc_cross.sh patch_fpc_win98.py /tmp/
RUN FPC_VERSION=${FPC_VERSION} FPC_WIN98=1 sh /tmp/build_fpc_cross.sh && \
    rm /tmp/build_fpc_cross.sh /tmp/patch_fpc_win98.py

# A 32-bit Wine prefix that says it is Windows 98.
ENV WINEPREFIX=/opt/wine-98 \
    WINEARCH=win32 \
    WINEDEBUG=-all \
    WINEDLLOVERRIDES="mscoree,mshtml="
RUN set -eux; \
    wineboot --init; \
    wine reg add 'HKCU\Software\Wine' /v Version /t REG_SZ /d win98 /f; \
    wineserver -w

# The compiler and Wine work together: C++ with exceptions, for 9x.
RUN set -eux; \
    cd /tmp; \
    printf '%s\n' '#include <cstdio>' '#include <stdexcept>' \
      'int main() { try { throw std::runtime_error("mingw98 ok"); } catch (const std::exception& e) { std::puts(e.what()); } }' > hello.cpp; \
    i686-pc-mingw32-g++ -std=c++17 -O2 -static-libgcc -static-libstdc++ hello.cpp -o hello.exe; \
    wine hello.exe | grep -q 'mingw98 ok'; \
    wineserver -w; \
    rm -f hello*

WORKDIR /src
CMD ["tools/build_windows_98.sh"]
