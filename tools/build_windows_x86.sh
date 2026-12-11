#!/usr/bin/env bash
# Build Ekron Realms for 32-bit Windows (XP SP3, Vista and later) with
# MinGW-w64, check that every program and DLL loads on Windows XP, run the
# tests under Wine and make ekron-realms-<version>-windows-x86.zip.
#
# Made for the container in tools/docker/windows-x86.Dockerfile
# (docker compose run --rm windows-x86), but any Linux with the same tools
# works. Variables:
#
#   BUILD_DIR    build folder (default: <repo>/build-windows-x86)
#   OUTPUT_DIR   where the .zip is copied (default: <repo>/output)
#   SDL2_DIR     SDL2's CMake folder (default: /opt/SDL2/cmake)
#   BUILD_TYPE   CMake build type (default: Release)
#   SKIP_TESTS=1 don't run ctest
#   CMAKE_FLAGS  more options for the CMake configure step
set -euo pipefail

src="$(cd "$(dirname "$0")/.." && pwd)"
build="${BUILD_DIR:-$src/build-windows-x86}"
out="${OUTPUT_DIR:-$src/output}"
jobs="$(nproc 2>/dev/null || echo 2)"

# shellcheck disable=SC2086 # CMAKE_FLAGS is a list of options
cmake -S "$src" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" \
    -DCMAKE_TOOLCHAIN_FILE="$src/cmake/toolchains/i686-w64-mingw32.cmake" \
    -DSDL2_DIR="${SDL2_DIR:-/opt/SDL2/cmake}" \
    ${CMAKE_FLAGS:-}
cmake --build "$build" -j"$jobs"

# Wine has the newer Windows functions, so it can't tell whether XP would
# load these; the import tables can.
python3 "$src/tools/check_pe_imports.py" --windows xp --spec-dir "$build/reactos-specs" \
    "$build"/ekron-realms.exe "$build"/*.dll

if [ "${SKIP_TESTS:-0}" != 1 ]; then
    ctest --test-dir "$build" --output-on-failure -j"$jobs"
fi

(cd "$build" && cpack -G ZIP)
mkdir -p "$out"
cp "$build"/ekron-realms-*-windows-x86.zip "$out"/
ls -l "$out"/ekron-realms-*-windows-x86.zip
