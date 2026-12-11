#!/bin/sh
# SDL 1.2 for Windows 95/98/ME, cross-built with the compiler from
# build_mingw98.sh: SDL.dll, its import library and headers in $PREFIX.
# SDL 2 needs Windows XP; SDL 1.2 still runs on 9x (windib video, waveOut
# audio, WGL for OpenGL).
set -eu

PREFIX=${PREFIX:-/opt/sdl12}
TARGET=${TARGET:-i686-pc-mingw32}
SDL12_COMMIT=${SDL12_COMMIT:-5e4a697ce85f31fd59579ccac7b7c416d454760e}
JOBS=${JOBS:-$(nproc)}
WORK=$(mktemp -d)

cd "$WORK"
curl -fsSL "https://codeload.github.com/libsdl-org/SDL-1.2/tar.gz/${SDL12_COMMIT}" | tar xz
cd "SDL-1.2-${SDL12_COMMIT}"
./configure --host=$TARGET --prefix="$PREFIX" --disable-static --enable-shared \
    --disable-directx --disable-stdio-redirect --disable-assembly
make -j"$JOBS"
make install
cd /
rm -rf "$WORK"
test -f "$PREFIX/bin/SDL.dll"
