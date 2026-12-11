#!/usr/bin/env bash
# Ekron Realms for Windows 95/98/ME (docs/WINDOWS98.md).
#
#   1. builds tools/win98/probe.cpp with the 9x compiler, checks that it and
#      SDL.dll only import what Windows 98 has, and runs it under Wine;
#   2. builds the game with that compiler, runs the tests under Wine and
#      writes output/windows98-report.txt (compile errors, tests, imports);
#   3. checks that what ships (ekron-realms.exe, ekron-realms-sdl.exe, the
#      Free Pascal DLLs) only imports what Windows 98 has;
#   4. makes ekron-realms-<version>-windows-98.zip (the game) and
#      ekron-realms-<version>-windows98-probe.zip (the probe and SDL.dll).
#
# The report is written whatever happens; the script fails afterwards when
# the build, a test or an import check failed. Made for the container in
# tools/docker/windows-98.Dockerfile (docker compose run --rm windows-98).
# Variables:
#
#   BUILD_DIR    build folder (default: <repo>/build-windows-98)
#   OUTPUT_DIR   where the .zip files and the report go (default: <repo>/output)
#   SDLDIR       SDL 1.2 (default: /opt/sdl12)
#   SKIP_TESTS=1 don't run ctest
set -euo pipefail

src="$(cd "$(dirname "$0")/.." && pwd)"
build="${BUILD_DIR:-$src/build-windows-98}"
out="${OUTPUT_DIR:-$src/output}"
sdl="${SDLDIR:-/opt/sdl12}"
jobs="$(nproc 2>/dev/null || echo 2)"
version="$(sed -n 's/^project(EkronRealms VERSION \([0-9.]*\).*/\1/p' "$src/CMakeLists.txt")"
cxx=i686-pc-mingw32-g++
game="$build/game"
check() { python3 "$src/tools/check_pe_imports.py" --windows 98 --spec-dir "$build/specs" "$@"; }
# SDL 1.2 opens files with CreateFileW and translates keys with ToUnicode
# only on NT; Windows 98 has both as stubs, so SDL.dll loads.
sdl_allow=(--allow-import kernel32.dll:CreateFileW --allow-import user32.dll:ToUnicode)
# The Free Pascal RTL (patched by tools/docker/patch_fpc_win98.py) still
# imports these W functions, but falls back to the A ones when they fail,
# as they do on 98 (stubs).
fpc_allow=()
for f in kernel32.dll:CreateFileW kernel32.dll:LoadLibraryW kernel32.dll:FormatMessageW \
    kernel32.dll:CompareStringW kernel32.dll:GetLocaleInfoW user32.dll:CharUpperBuffW user32.dll:CharLowerBuffW; do
    fpc_allow+=(--allow-import "$f")
done

mkdir -p "$build" "$out"

# 1. the probe
"$cxx" -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINDOWS=0x0410 -DWINVER=0x0410 \
    -static-libgcc -static-libstdc++ "$src/tools/win98/probe.cpp" -o "$build/probe98.exe"
check "$build/probe98.exe"
check "${sdl_allow[@]}" "$sdl/bin/SDL.dll"
wine "$build/probe98.exe" | tee "$build/probe98.log"
grep -q 'probe ok' "$build/probe98.log"

# 2. the game, the tests and the report
build_rc=0 test_rc=0 import_rc=0
gap="$out/windows98-report.txt"
set +e
{
    echo "Ekron Realms $version with i686-pc-mingw32 ($("$cxx" --version | head -n 1))"
    echo
    if [ -f /opt/mingw98/libstdc++-c99-checks.txt ]; then
        echo "libstdc++ C99 checks (build_mingw98.sh turns STDIO and STDLIB on for C++11):"
        cat /opt/mingw98/libstdc++-c99-checks.txt
        echo
    fi
    cxxconfig=$(find /opt/mingw98 -path '*/bits/c++config.h' | head -n 1)
    if [ -n "$cxxconfig" ]; then
        echo "libstdc++ clocks (without USE_CLOCK_MONOTONIC, sys/win98/compat/ekron98_chrono.cpp supplies them):"
        grep -E '_GLIBCXX_USE_(CLOCK_MONOTONIC|CLOCK_REALTIME|GETTIMEOFDAY)' "$cxxconfig" || echo "  none"
        echo
    fi
    cmake -S "$src" -B "$game" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$src/cmake/toolchains/i686-pc-mingw32.cmake" \
        -DSDL12_DIR="$sdl" > "$build/configure.log" 2>&1
    echo "configure: exit $?"
    grep -E 'Windows target|platform layers|Intro video backend' "$build/configure.log"
    cmake --build "$game" -j"$jobs" -- -k 0 > "$build/build.log" 2>&1
    echo "build: exit $?"
    echo
    echo "Compile errors (first of each file):"
    grep -E '^[^ ]+:[0-9]+:[0-9]+: (fatal )?error:' "$build/build.log" | sort -u -t: -k1,1 | head -n 60
    grep -E 'undefined reference|cannot find -l' "$build/build.log" | sort -u | head -n 20
    echo
    echo "Targets that failed: $(grep -c '^FAILED:' "$build/build.log")"
    echo
    if [ "${SKIP_TESTS:-0}" != 1 ]; then
        echo "Tests under Wine:"
        (cd "$game" && ctest -j"$jobs" --timeout 300 > "$build/ctest.log" 2>&1)
        echo "ctest: exit $?"
        grep -E 'tests passed|\*\*\*|Failed|Not Run' "$build/ctest.log" | head -n 40
        (cd "$game" && ctest -R '^realms_win98_sdl2_subset$' -V --timeout 60 2>&1) | grep -oE 'steady_clock.*' | head -n 3
        for exe in realms_win98_sdl2_subset_test realms_quake2_module_test; do
            [ -f "$game/$exe.exe" ] || continue
            echo "steady_clock in $exe: $("${cxx%g++}nm" -C "$game/$exe.exe" 2>/dev/null |
                grep -E 'monotonicNanoseconds|steady_clock::now|gettimeofday' | awk '{print $2, $3, $4}' | paste -sd ',' -)"
        done
        echo
        echo "Output of the failing tests:"
        failed=$(grep -oE 'Test +#[0-9]+: [A-Za-z0-9_]+ \.+\*\*\*Failed' "$build/ctest.log" | awk '{print $3}' | head -n 8)
        for t in $failed; do
            echo "--- $t"
            out=$( (cd "$game" && ctest -R "^$t\$" --output-on-failure --timeout 120 2>&1) )
            { echo "$out" | grep -E 'FAIL|[Aa]ssert|rror|err:|terminate|xception|[0-9]+ checks|timedemo:|steady_clock step' | head -n 12
              echo "$out" | grep -vE '^\s*$|^(Test project|  *Start |Total Test time|The following tests|Errors while|[0-9]+% tests passed)|\(Failed\)$' | tail -n 3
            } | awk '!seen[$0]++'
        done
        echo
    fi
    echo "Imports of everything built (tests too):"
    built=$(find "$game" -maxdepth 1 \( -name '*.exe' -o -name '*.dll' \) | sort)
    if [ -n "$built" ]; then
        # shellcheck disable=SC2086
        check "${fpc_allow[@]}" "${sdl_allow[@]}" --allow-dll SDL.dll $built
    fi
} 2>&1 | tee "$gap"
grep -q '^build: exit 0$' "$gap" || build_rc=1
if [ "${SKIP_TESTS:-0}" != 1 ]; then grep -q '^ctest: exit 0$' "$gap" || test_rc=1; fi
set -e

# 3. what ships
if [ "$build_rc" = 0 ]; then
    shipped=("$game/ekron-realms.exe")
    [ -f "$game/ekron-realms-sdl.exe" ] && shipped+=("$game/ekron-realms-sdl.exe")
    for dll in "$game"/realms_core.dll "$game"/realms_game.dll; do
        [ -f "$dll" ] && shipped+=("$dll")
    done
    echo "Shipped files: ${shipped[*]##*/}"
    check "${fpc_allow[@]}" --allow-dll SDL.dll "${shipped[@]}" || import_rc=1
fi

# 4. the zips
if [ "$build_rc" = 0 ]; then
    (cd "$game" && rm -f ekron-realms-*-windows-98.zip && cpack -G ZIP > "$build/cpack.log")
    cp "$game"/ekron-realms-*-windows-98.zip "$out/"
    ls -l "$out"/ekron-realms-*-windows-98.zip
fi

pkg="ekron-realms-$version-windows98-probe"
rm -rf "${build:?}/$pkg" && mkdir -p "$build/$pkg"
cp "$build/probe98.exe" "$sdl/bin/SDL.dll" "$build/$pkg/"
cat > "$build/$pkg/README.txt" <<EOF
Ekron Realms $version - Windows 98 probe

probe98.exe checks that programs from the Windows 98 compiler run on this
computer: open a Command Prompt (MS-DOS Prompt) here and type

    probe98 > probe98.txt

then send probe98.txt. Every line should say "ok" and the last one
"probe ok". If Windows says a file or "procedure entry point" is missing,
send that message too.
EOF
sed -i 's/$/\r/' "$build/$pkg/README.txt"
(cd "$build" && rm -f "$pkg.zip" && zip -qr "$pkg.zip" "$pkg")
cp "$build/$pkg.zip" "$out/"
ls -l "$out/$pkg.zip"

echo "build: $build_rc, tests: $test_rc, shipped imports: $import_rc"
[ "$build_rc" = 0 ] && [ "$test_rc" = 0 ] && [ "$import_rc" = 0 ]
