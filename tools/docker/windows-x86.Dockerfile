# -----------------------------------------------------------------------------
# Ekron Realms for 32-bit Windows (XP SP3, Vista and later), cross-built on
# Ubuntu 24.04, with the tests run under 32-bit Wine.
#
# The image holds the tools only; the source is mounted at /src and the build
# goes to /src/build-windows-x86, the package to /src/output:
#
#   docker compose run --rm windows-x86
#
# or without compose:
#
#   docker build --platform linux/amd64 -t ekron-windows-x86 \
#     -f tools/docker/windows-x86.Dockerfile tools/docker
#   docker run --rm --platform linux/amd64 -v "$PWD:/src" ekron-windows-x86
#
# Always linux/amd64: Wine runs 32-bit Windows programs only on an x86 Linux.
# On an Apple Silicon Mac, Docker Desktop emulates it (Rosetta, or QEMU when
# "Use Rosetta for x86_64/amd64 emulation" is off), which is slower but works.
#
#   MinGW-w64 (i686, posix threads)   the C++ client and tests
#   Free Pascal 3.2.2 i386-win32      realms_core.dll and realms_game.dll,
#                                     cross compiler built from fpc-source
#   SDL2 (official MinGW package)     SDL2.dll
#   Wine (32-bit prefix, set to XP)   ctest and the programs
# -----------------------------------------------------------------------------
FROM --platform=linux/amd64 ubuntu:24.04

ARG SDL2_VERSION=2.32.10
ARG FPC_VERSION=3.2.2

ENV DEBIAN_FRONTEND=noninteractive
RUN dpkg --add-architecture i386 && \
    apt-get update && \
    apt-get install -y --no-install-recommends \
        ca-certificates curl make cmake ninja-build python3 zip unzip \
        gcc-mingw-w64-i686-posix g++-mingw-w64-i686-posix \
        binutils-mingw-w64-i686 mingw-w64-i686-dev \
        fpc fpc-source \
        wine wine32:i386 && \
    apt-get clean && rm -rf /var/lib/apt/lists/*

# Free Pascal i386-win32 cross compiler (ppcross386) and its units. Windows
# targets use Free Pascal's own assembler and linker, so no binutils are run.
RUN set -eux; \
    cp -a /usr/share/fpcsrc/${FPC_VERSION} /tmp/fpcsrc; \
    cd /tmp/fpcsrc; \
    make crossall OS_TARGET=win32 CPU_TARGET=i386 BINUTILSPREFIX=i686-w64-mingw32-; \
    make crossinstall OS_TARGET=win32 CPU_TARGET=i386 BINUTILSPREFIX=i686-w64-mingw32- INSTALL_PREFIX=/usr/local; \
    ln -sf /usr/local/lib/fpc/${FPC_VERSION}/ppcross386 /usr/local/bin/ppcross386; \
    printf '#ifdef win32\n-Fu/usr/local/lib/fpc/$fpcversion/units/$fpctarget/*\n#endif\n' >> /etc/fpc.cfg; \
    cd /; rm -rf /tmp/fpcsrc

# SDL2's MinGW development package: headers, import library, SDL2.dll.
RUN set -eux; \
    curl -fsSL "https://github.com/libsdl-org/SDL/releases/download/release-${SDL2_VERSION}/SDL2-devel-${SDL2_VERSION}-mingw.tar.gz" \
      | tar xz -C /opt; \
    mv "/opt/SDL2-${SDL2_VERSION}" /opt/SDL2; \
    test -f /opt/SDL2/i686-w64-mingw32/bin/SDL2.dll
ENV SDL2_DIR=/opt/SDL2/cmake

# A 32-bit Wine prefix that says it is Windows XP. No Mono or Gecko (and no
# dialog asking for them): nothing here needs .NET or a browser.
ENV WINEPREFIX=/opt/wine-x86 \
    WINEARCH=win32 \
    WINEDEBUG=-all \
    WINEDLLOVERRIDES="mscoree,mshtml="
RUN set -eux; \
    wineboot --init; \
    wine reg add 'HKCU\Software\Wine' /v Version /t REG_SZ /d winxp /f; \
    wineserver -w

# The cross compiler and Wine work together: a Pascal program for i386-win32.
RUN set -eux; \
    cd /tmp; \
    printf 'program hello; begin writeln(%s); end.\n' "'fpc i386-win32 ok'" > hello.pas; \
    fpc -Twin32 -Pi386 hello.pas; \
    wine hello.exe | grep -q 'fpc i386-win32 ok'; \
    wineserver -w; \
    rm -f hello*

WORKDIR /src
CMD ["tools/build_windows_x86.sh"]
