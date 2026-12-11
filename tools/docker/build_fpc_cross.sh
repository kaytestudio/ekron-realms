#!/bin/sh
# Free Pascal i386-win32 cross compiler (ppcross386) and its RTL, built from
# the Free Pascal sources (official GitHub mirror) with the distribution's
# fpc, and installed under /usr/local. Windows targets use Free Pascal's own
# assembler and linker, so no binutils are run. Used by windows-x86.Dockerfile
# and windows-98.Dockerfile; with FPC_WIN98=1 the RTL is patched for Windows
# 95/98/ME first (patch_fpc_win98.py, next to this script) and built with
# SUPPORT_WIN95.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"

ver="${FPC_VERSION:-3.2.2}"
tag="release_$(echo "$ver" | tr . _)"
work=/tmp/fpcsrc

rm -rf "$work" && mkdir -p "$work"
curl -fsSL "https://codeload.github.com/fpc/FPCSource/tar.gz/refs/tags/$tag" |
    tar xz -C "$work" --strip-components=1 --exclude='*/tests/*' --exclude='*/installer/*'
cd "$work"
crossopt=""
if [ "${FPC_WIN98:-0}" = 1 ]; then
    python3 "$here/patch_fpc_win98.py" "$work"
    crossopt="-dSUPPORT_WIN95"
fi
# Compiler and RTL only (buildbase/installbase): the core and the game
# module use no other units.
make buildbase CROSSINSTALL=1 OS_TARGET=win32 CPU_TARGET=i386 CROSSOPT="$crossopt"
make installbase CROSSINSTALL=1 OS_TARGET=win32 CPU_TARGET=i386 INSTALL_PREFIX=/usr/local
ln -sf "/usr/local/lib/fpc/$ver/ppcross386" /usr/local/bin/ppcross386
printf '#ifdef win32\n-Fu/usr/local/lib/fpc/$fpcversion/units/$fpctarget/*\n#endif\n' >> /etc/fpc.cfg
cd /
rm -rf "$work"
ls -l /usr/local/bin/ppcross386 "/usr/local/lib/fpc/$ver/units/i386-win32"
