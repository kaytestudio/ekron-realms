#!/usr/bin/env bash
# Windows 95/98/ME: the first steps of the port (docs/WINDOWS98.md).
#
#   1. builds tools/win98/probe.cpp with the 9x compiler, checks that it and
#      SDL.dll only import what Windows 98 has, and runs it under Wine;
#   2. reports how far the game is from building with that compiler: it
#      configures the project for it and builds as much as it can, then
#      checks the imports of what was built (report only, never fails);
#   3. makes ekron-realms-<version>-windows98-probe.zip with the probe and
#      SDL.dll, to try on a real Windows 98 machine.
#
# Made for the container in tools/docker/windows-98.Dockerfile
# (docker compose run --rm windows-98). Variables:
#
#   BUILD_DIR    build folder (default: <repo>/build-windows-98)
#   OUTPUT_DIR   where the .zip and the report go (default: <repo>/output)
#   SDLDIR       SDL 1.2 (default: /opt/sdl12)
set -euo pipefail

src="$(cd "$(dirname "$0")/.." && pwd)"
build="${BUILD_DIR:-$src/build-windows-98}"
out="${OUTPUT_DIR:-$src/output}"
sdl="${SDLDIR:-/opt/sdl12}"
jobs="$(nproc 2>/dev/null || echo 2)"
version="$(sed -n 's/^project(EkronRealms VERSION \([0-9.]*\).*/\1/p' "$src/CMakeLists.txt")"
cxx=i686-pc-mingw32-g++
check() { python3 "$src/tools/check_pe_imports.py" --windows 98 --spec-dir "$build/specs" "$@"; }

mkdir -p "$build" "$out"

# 1. the probe
"$cxx" -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINDOWS=0x0410 -DWINVER=0x0410 \
    -static-libgcc -static-libstdc++ "$src/tools/win98/probe.cpp" -o "$build/probe98.exe"
check "$build/probe98.exe"
# SDL 1.2 opens files with CreateFileW and translates keys with ToUnicode
# only on NT; Windows 98 has both as stubs, so SDL.dll loads.
check --allow-import kernel32.dll:CreateFileW --allow-import user32.dll:ToUnicode "$sdl/bin/SDL.dll"
wine "$build/probe98.exe" | tee "$build/probe98.log"
grep -q 'probe ok' "$build/probe98.log"

# 2. how far the game is
gap="$out/windows98-report.txt"
{
    echo "Ekron Realms $version with i686-pc-mingw32 ($("$cxx" --version | head -n 1))"
    echo
    if [ -f /opt/mingw98/libstdc++-c99-checks.txt ]; then
        echo "libstdc++ C99 checks (build_mingw98.sh turns STDIO and STDLIB on for C++11):"
        cat /opt/mingw98/libstdc++-c99-checks.txt
        echo
    fi
    set +e
    cmake -S "$src" -B "$build/game" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$src/cmake/toolchains/i686-pc-mingw32.cmake" \
        -DENABLE_DESKTOP_SANDBOX=OFF > "$build/configure.log" 2>&1
    echo "configure: exit $?"
    cmake --build "$build/game" -j"$jobs" -- -k 0 > "$build/build.log" 2>&1
    echo "build: exit $?"
    echo
    echo "Compile errors (first of each file):"
    grep -E '^[^ ]+:[0-9]+:[0-9]+: (fatal )?error:' "$build/build.log" | sort -u -t: -k1,1 | head -n 60
    echo
    echo "Targets that failed: $(grep -c '^FAILED:' "$build/build.log")"
    echo
    echo "Tests under Wine (what was built):"
    (cd "$build/game" && ctest -j"$jobs" --timeout 300 > "$build/ctest.log" 2>&1)
    echo "ctest: exit $?"
    grep -E 'tests passed|\*\*\*|Failed|Not Run' "$build/ctest.log" | head -n 40
    echo
    echo "Imports of what was built:"
    built=$(find "$build/game" -maxdepth 1 \( -name '*.exe' -o -name '*.dll' \) | sort)
    if [ -n "$built" ]; then
        # shellcheck disable=SC2086
        check $built
    fi
    set -e
} 2>&1 | tee "$gap"

# 3. the zip
pkg="ekron-realms-$version-windows98-probe"
rm -rf "${build:?}/$pkg" && mkdir -p "$build/$pkg"
cp "$build/probe98.exe" "$sdl/bin/SDL.dll" "$build/$pkg/"
cat > "$build/$pkg/README.txt" <<EOF
Ekron Realms $version - Windows 98 probe

Not the game yet. probe98.exe checks that programs from the Windows 98
compiler run on this computer: open a Command Prompt (MS-DOS Prompt) here
and type

    probe98 > probe98.txt

then send probe98.txt. Every line should say "ok" and the last one
"probe ok". If Windows says a file or "procedure entry point" is missing,
send that message too.
EOF
sed -i 's/$/\r/' "$build/$pkg/README.txt"
(cd "$build" && rm -f "$pkg.zip" && zip -qr "$pkg.zip" "$pkg")
cp "$build/$pkg.zip" "$out/"
ls -l "$out/$pkg.zip"
