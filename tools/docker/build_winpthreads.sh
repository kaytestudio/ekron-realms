#!/bin/sh
# Rebuild MinGW-w64's winpthreads for Windows XP and install it over Ubuntu's.
# Ubuntu builds it for Windows 10 headers, so its libwinpthread.a calls
# GetTickCount64 (Vista and later); built for XP it uses
# QueryPerformanceCounter instead. GCC's posix thread model links it into
# every program (std::thread, std::mutex). Used by windows-x86.Dockerfile.
set -eu

ver="${MINGW_VERSION:-11.0.1}"   # Ubuntu 24.04's mingw-w64
host=i686-w64-mingw32
work=/tmp/winpthreads

rm -rf "$work" && mkdir -p "$work"
curl -fsSL "https://codeload.github.com/mingw-w64/mingw-w64/tar.gz/refs/tags/v$ver" |
    tar xz -C "$work" --strip-components=3 "mingw-w64-$ver/mingw-w64-libraries/winpthreads"
cd "$work"
./configure --host=$host --prefix=/usr/$host --enable-static --enable-shared \
    CC=$host-gcc-posix CFLAGS="-O2 -D_WIN32_WINNT=0x0501 -DWINVER=0x0501" > /dev/null
make -j"$(nproc)" > /dev/null
make install > /dev/null
cd /
rm -rf "$work"
if $host-nm /usr/$host/lib/libwinpthread.a | grep -q GetTickCount64; then
    echo "libwinpthread.a still calls GetTickCount64" >&2
    exit 1
fi
ls -l /usr/$host/lib/libwinpthread.a /usr/$host/lib/libpthread.a
