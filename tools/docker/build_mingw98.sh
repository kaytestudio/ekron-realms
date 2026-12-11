#!/bin/sh
# A GCC cross compiler for Windows 95/98/ME (and every later Windows):
# i686-pc-mingw32 with the MinGW.org runtime (mingwrt, w32api), which links
# programs against msvcrt.dll and the ANSI Win32 API that Windows 9x has.
# MinGW-w64 (the XP build's compiler) needs Windows XP.
#
#   binutils 2.32, GCC 9.5.0 (C and C++, win32 threads, dwarf2 exceptions,
#   no std::filesystem: libstdc++'s needs MinGW-w64, and would use the W
#   file functions that 98 doesn't have anyway)
#   and MinGW.org WSL 5.4.2 (the last release; MinGW.org shipped GCC 9.2
#   with it), installed to $PREFIX (/opt/mingw98).
#
# Needs: curl, make, gcc, g++, autoconf, libgmp-dev, libmpfr-dev, libmpc-dev,
# texinfo, bison, flex, xz-utils and gawk (mingwrt's Makefile uses gensub).
set -eu

PREFIX=${PREFIX:-/opt/mingw98}
TARGET=i686-pc-mingw32
BINUTILS_VERSION=${BINUTILS_VERSION:-2.32}
GCC_VERSION=${GCC_VERSION:-9.5.0}
WSL_TAG=${WSL_TAG:-wsl-5.4.2-release}
JOBS=${JOBS:-$(nproc)}
WORK=$(mktemp -d)
export PATH="$PREFIX/bin:$PATH"

cd "$WORK"
curl -fsSL "https://ftp.gnu.org/gnu/binutils/binutils-${BINUTILS_VERSION}.tar.xz" | tar xJ
curl -fsSL "https://ftp.gnu.org/gnu/gcc/gcc-${GCC_VERSION}/gcc-${GCC_VERSION}.tar.xz" | tar xJ
curl -fsSL "https://codeload.github.com/mingw-w32/mingw-org-wsl/tar.gz/refs/tags/${WSL_TAG}" | tar xz
WSL_SRC="$WORK/mingw-org-wsl-${WSL_TAG}"

# libstdc++'s std::filesystem (src/c++17/fs_*.cc, always built in GCC 9)
# only compiles against MinGW-w64; leave it out.
sed -i -e 's/\bcow-fs_\(dir\|ops\|path\)\.\(lo\|cc\)\b//g' -e 's/\bfs_\(dir\|ops\|path\)\.lo\b//g' \
    -e '/^\tfs_\(dir\|ops\|path\)\.cc \\$/d' "gcc-${GCC_VERSION}/libstdc++-v3/src/c++17/Makefile.in"
if grep -q 'fs_ops' "gcc-${GCC_VERSION}/libstdc++-v3/src/c++17/Makefile.in"; then exit 1; fi

# libgcc's win32 mutexes call CreateSemaphoreW, which Windows 98 only has as
# a stub; the A function is the same with a NULL name.
sed -i 's/CreateSemaphoreW (/CreateSemaphoreA (/g' "gcc-${GCC_VERSION}/libgcc/config/i386/gthr-win32.h" \
    "gcc-${GCC_VERSION}/libgcc/config/i386/gthr-win32.c"
if grep -q 'CreateSemaphoreW' "gcc-${GCC_VERSION}/libgcc/config/i386/gthr-win32.h"; then exit 1; fi

# 1. binutils
mkdir build-binutils && cd build-binutils
"../binutils-${BINUTILS_VERSION}/configure" --target=$TARGET --prefix="$PREFIX" --with-sysroot="$PREFIX" \
    --disable-nls --disable-werror --disable-multilib
make -j"$JOBS"
make install
cd "$WORK"

# The sysroot: headers and libraries in $PREFIX/$TARGET, which GCC's mingw
# configuration looks for as /mingw (NATIVE_SYSTEM_HEADER_DIR /mingw/include).
mkdir -p "$PREFIX/$TARGET"
ln -sfn "$TARGET" "$PREFIX/mingw"

# 2. the runtime and API headers (configure only has to compile, so the
# build machine's gcc does for now)
# (as MinGW.org's source tarballs do: each part gets the top aclocal.m4)
(cd "$WSL_SRC" && autoconf &&
    for d in mingwrt w32api; do cp aclocal.m4 "$d/" && (cd "$d" && autoconf -I ..); done)
mkdir build-wsl-headers && cd build-wsl-headers
"$WSL_SRC/configure" --host=$TARGET --build="$(gcc -dumpmachine)" --prefix="$PREFIX/$TARGET" CC=gcc
make install-headers
cd "$WORK"

# _mingw.h includes <features.h>, which MinGW.org's installer (mingw-get,
# var/features.lua) writes; this is its default.
cat > "$PREFIX/$TARGET/include/features.h" <<'FEATURES'
/* features.h: MinGW.org runtime features (the default of mingw-get's
 * var/features.lua in MinGW.org WSL). */
#ifndef __MINGW_FEATURES__
#pragma GCC system_header
#define __MINGW_FEATURES__    (__MINGW_FEATURES_BEGIN__)        \
 __MINGW_FEATURE_IGNORE__     (__MINGW_ANSI_STDIO__)            \
 __MINGW_FEATURE_IGNORE__     (__MINGW_LC_MESSAGES__)           \
 __MINGW_FEATURE_IGNORE__     (__MINGW_LC_ENVVARS__)            \
 __MINGW_FEATURES_END__
#endif
FEATURES

# 3. the C and C++ compilers
mkdir build-gcc && cd build-gcc
"../gcc-${GCC_VERSION}/configure" --target=$TARGET --prefix="$PREFIX" --with-sysroot="$PREFIX" \
    --enable-languages=c,c++ --enable-threads=win32 --disable-sjlj-exceptions --with-dwarf2 \
    --disable-shared --enable-static --disable-nls --disable-multilib --disable-win32-registry \
    --disable-libstdcxx-filesystem-ts \
    --disable-libgomp --disable-libssp --disable-libquadmath --disable-lto --with-arch=i686 --with-tune=generic
make -j"$JOBS" all-gcc
make install-gcc
cd "$WORK"

# The objects don't depend on the generated headers, so a parallel make can
# compile them first: generate those before.
# The top Makefile also hides a failure in mingwrt when w32api builds, so
# build and install each part on its own.
wsl_generated_headers() {
    for d in mingwrt w32api; do make -C "$d" _mingw.h w32api.h; done
}
wsl_build() {
    for d in mingwrt w32api; do make -C "$d" -j"$JOBS" && make -C "$d" install; done
}

# 4. mingwrt and w32api, built with that compiler
mkdir build-wsl && cd build-wsl
"$WSL_SRC/configure" --host=$TARGET --build="$(gcc -dumpmachine)" --prefix="$PREFIX/$TARGET"
wsl_generated_headers
wsl_build
cd "$WORK"

# 5. libgcc and libstdc++
cd build-gcc
make -j"$JOBS"
make install
cd "$WORK"

# libgcc, libmingwex and libmingw32 need each other (emutls uses
# __mingwthr_key_dtor and kernel32), and GCC's link order "%G %L %G" leaves
# kernel32 before the second libgcc: link the runtime libraries as a group.
specs="$(dirname "$("$TARGET-gcc" -print-libgcc-file-name)")/specs"
"$TARGET-gcc" -dumpspecs | awk '
    prev == "*link_gcc_c_sequence:" { print "--start-group %G %L --end-group"; prev = ""; next }
    { print; prev = $0 }' > "$specs"
grep -A1 '^\*link_gcc_c_sequence:' "$specs"
grep -q -- '--start-group %G %L --end-group' "$specs"

# libstdc++'s configure leaves out the C99 parts of <cstdio> and <cstdlib>
# (std::snprintf, std::to_string, std::stoll...) with this runtime, although
# its headers declare them for C++11 and libmingwex has them. Keep what it
# found for the record, then turn them on for C++11 and later.
cxxconfig="$PREFIX/$TARGET/include/c++/$GCC_VERSION/$TARGET/bits/c++config.h"
awk '/checking for ISO C99/ { c = $0; next } c && /result:/ { print c " -> " $NF; c = "" }' \
    "$WORK/build-gcc/$TARGET/libstdc++-v3/config.log" > "$PREFIX/libstdc++-c99-checks.txt" || true
grep -n 'USE_C99' "$cxxconfig" >> "$PREFIX/libstdc++-c99-checks.txt" || true
sed -i -e 's|^/\* #undef _GLIBCXX11_USE_C99_STDIO \*/|#define _GLIBCXX11_USE_C99_STDIO 1|' \
    -e 's|^/\* #undef _GLIBCXX11_USE_C99_STDLIB \*/|#define _GLIBCXX11_USE_C99_STDLIB 1|' "$cxxconfig"
grep -q '^#define _GLIBCXX11_USE_C99_STDIO 1' "$cxxconfig"
grep -q '^#define _GLIBCXX11_USE_C99_STDLIB 1' "$cxxconfig"

# 6. mingwrt and w32api again, now that the compiler can link: the stage 2
# parts (mingwm10.dll and the rest) need libgcc.
rm -rf build-wsl && mkdir build-wsl && cd build-wsl
"$WSL_SRC/configure" --host=$TARGET --build="$(gcc -dumpmachine)" --prefix="$PREFIX/$TARGET"
wsl_generated_headers
wsl_build
cd /

rm -rf "$WORK"
"$TARGET-g++" --version | head -n 1
