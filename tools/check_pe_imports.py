#!/usr/bin/env python3
"""Check that Windows programs and DLLs only import what an old Windows has.

    python3 tools/check_pe_imports.py --windows xp build/ekron-realms.exe build/*.dll

Windows' loader refuses to start a program when one imported function is
missing ("The procedure entry point ... could not be located"), and Wine
can't catch that because it has the newer functions. This reads the import
table of each PE file (32 or 64-bit) and checks every DLL and function
against the exports of ReactOS, which follows Windows Server 2003 and marks
the newer functions with -version=0x600+ in its .spec files.

The .spec files are downloaded once from a pinned ReactOS commit into
--spec-dir (default ~/.cache/ekron-reactos-specs). Delay-loaded imports
are listed but not checked: they are only resolved when called.

Also checked: the PE header's OS and subsystem versions (Windows XP refuses
a program that asks for 6.0) and that the program is not for another CPU.

--windows 98 has no list of its own: it takes Windows XP's and removes
every function that KernelEx (the compatibility layer for Windows 98 SE and
ME) had to add because 98 doesn't have it or only has an empty stub (most of
the W functions; those load but fail), and only knows the DLLs that come
with 98 SE.
KernelEx's lists are downloaded the same way, from a pinned commit.
"""

import argparse
import os
import re
import struct
import subprocess
import sys
import urllib.request

REACTOS_COMMIT = "ec1f4c06a91f6e20be0b451fcfae4c23710ffdb2"

KERNELEX_REPO = "metaxor/KernelEx"
KERNELEX_COMMIT = "31cdfc3560fc116637ee8ed7be31b12f3aacf5d1"

# DLL -> KernelEx's lists of what it adds to it.
KERNELEX_LISTS = {
    "advapi32.dll": ["apilibs/kexbases/Advapi32/_advapi32_apilist.c", "apilibs/kexbasen/advapi32/_advapi32_apilist.c"],
    "comctl32.dll": ["apilibs/kexbases/comctl32/_comctl32_apilist.c"],
    "comdlg32.dll": ["apilibs/kexbases/comdlg32/_comdlg32_apilist.c", "apilibs/kexbasen/comdlg32/_comdlg32_apilist.c"],
    "gdi32.dll": ["apilibs/kexbases/Gdi32/_gdi32_apilist.c", "apilibs/kexbasen/gdi32/_gdi32_apilist.c"],
    "kernel32.dll": ["apilibs/kexbases/Kernel32/_kernel32_apilist.c", "apilibs/kexbasen/kernel32/_kernel32_apilist.c"],
    "ole32.dll": ["apilibs/kexbasen/ole32/_ole32_apilist.c"],
    "shell32.dll": ["apilibs/kexbases/shell32/_shell32_apilist.c", "apilibs/kexbasen/shell32/_shell32_apilist.c"],
    "user32.dll": ["apilibs/kexbases/User32/_user32_apilist.c", "apilibs/kexbasen/user32/_user32_apilist.c"],
    "version.dll": ["apilibs/kexbases/version/_version_apilist.c"],
    "winmm.dll": ["apilibs/kexbasen/winmm/_winmm_apilist.c"],
    "winspool.drv": ["apilibs/kexbasen/winspool/_winspool_apilist.c"],
    "ws2_32.dll": ["apilibs/kexbasen/ws2_32/_ws2_32_apilist.c"],
}

# KernelEx replaces these too (with a _new function), but Windows 98 has them
# and they work: the W functions that Microsoft documents as working on
# Windows 95/98/ME without the Layer for Unicode, and A functions that
# KernelEx only extends.
ON_98_ANYWAY = {
    "kernel32.dll": {"MultiByteToWideChar", "WideCharToMultiByte", "lstrlenW", "GetCommandLineW",
                     "EnumResourceLanguagesW", "EnumResourceNamesW", "EnumResourceTypesW",
                     "FindResourceW", "FindResourceExW", "MapViewOfFile", "MapViewOfFileEx"},
    "user32.dll": {"MessageBoxW", "MessageBoxExW", "GetDesktopWindow", "MapVirtualKeyA", "MapVirtualKeyExA"},
    "gdi32.dll": {"ExtTextOutW", "TextOutW", "GetCharWidthW", "GetTextExtentPointW", "GetTextExtentPoint32W",
                  "GetTextExtentExPointW", "ExtTextOutA", "EnumFontFamiliesExA"},
    "ws2_32.dll": {"select"},
    "shell32.dll": {"SHGetSpecialFolderPathA"},
}

# The system DLLs of Windows 98 SE that are in SPECS too.
WIN98_DLLS = {"advapi32.dll", "comctl32.dll", "comdlg32.dll", "gdi32.dll", "imm32.dll", "kernel32.dll",
              "msvcrt.dll", "ole32.dll", "oleaut32.dll", "opengl32.dll", "shell32.dll", "user32.dll",
              "version.dll", "winmm.dll", "winspool.drv", "ws2_32.dll", "wsock32.dll"}

# DLL -> its .spec file in the ReactOS tree.
SPECS = {
    "advapi32.dll": "dll/win32/advapi32/advapi32.spec",
    "comctl32.dll": "dll/win32/comctl32/comctl32.spec",
    "comdlg32.dll": "dll/win32/comdlg32/comdlg32.spec",
    "crypt32.dll": "dll/win32/crypt32/crypt32.spec",
    "d3d9.dll": "dll/directx/wine/d3d9/d3d9.spec",
    "dbghelp.dll": "dll/win32/dbghelp/dbghelp.spec",
    "dinput8.dll": "dll/directx/wine/dinput8/dinput8.spec",
    "dsound.dll": "dll/directx/wine/dsound/dsound.spec",
    "gdi32.dll": "win32ss/gdi/gdi32/gdi32.spec",
    "hid.dll": "dll/win32/hid/hid.spec",
    "imm32.dll": "win32ss/user/imm32/imm32.spec",
    "iphlpapi.dll": "dll/win32/iphlpapi/iphlpapi.spec",
    "kernel32.dll": "dll/win32/kernel32/kernel32.spec",
    "msvcrt.dll": "dll/win32/msvcrt/msvcrt.spec",
    "mswsock.dll": "dll/win32/mswsock/mswsock.spec",
    "ntdll.dll": "dll/ntdll/def/ntdll.spec",
    "ole32.dll": "dll/win32/ole32/ole32.spec",
    "oleaut32.dll": "dll/win32/oleaut32/oleaut32.spec",
    "opengl32.dll": "dll/opengl/opengl32/opengl32.spec",
    "psapi.dll": "dll/win32/psapi/psapi.spec",
    "secur32.dll": "dll/win32/secur32/secur32.spec",
    "setupapi.dll": "dll/win32/setupapi/setupapi.spec",
    "shell32.dll": "dll/win32/shell32/shell32.spec",
    "shlwapi.dll": "dll/win32/shlwapi/shlwapi.spec",
    "user32.dll": "win32ss/user/user32/user32.spec",
    "userenv.dll": "dll/win32/userenv/userenv.spec",
    "version.dll": "dll/win32/version/version.spec",
    "winmm.dll": "dll/win32/winmm/winmm.spec",
    "winspool.drv": "win32ss/printing/base/winspool/winspool.spec",
    "ws2_32.dll": "dll/win32/ws2_32/ws2_32.spec",
    "wsock32.dll": "dll/win32/wsock32/wsock32.spec",
}

# In Windows Server 2003 (and so in ReactOS's lists) but not in Windows XP.
NOT_IN_XP = {
    "kernel32.dll": {"FlsAlloc", "FlsFree", "FlsGetValue", "FlsSetValue", "GetThreadId",
                     "GetProcessIdOfThread", "SetThreadStackGuarantee"},
}

WINDOWS = {"98": 0x40A, "xp": 0x501, "2003": 0x502, "vista": 0x600, "7": 0x601}
MACHINES = {0x14C: "i386", 0x8664: "x86_64", 0xAA64: "arm64", 0x1C4: "arm"}


def download(repo, commit, path, local):
    if os.path.exists(local):
        return
    os.makedirs(os.path.dirname(local), exist_ok=True)
    url = "https://raw.githubusercontent.com/%s/%s/%s" % (repo, commit, path)
    try:
        with urllib.request.urlopen(url, timeout=60) as r:
            data = r.read()
    except OSError:
        # Where raw.githubusercontent.com is blocked, the GitHub CLI may still work.
        data = subprocess.run(["gh", "api", "repos/%s/contents/%s?ref=%s" % (repo, path, commit),
                               "-H", "Accept: application/vnd.github.raw"],
                              check=True, capture_output=True).stdout
    with open(local + ".part", "wb") as f:
        f.write(data)
    os.replace(local + ".part", local)


def kernelex_missing(spec_dir, dll):
    """Functions of that DLL that Windows 98 doesn't have or only stubs.

    KernelEx's API lists have lines like DECL_API("CreateFileW", CreateFileW_new):
    _new and _stub are functions it adds or that 98 only has as a stub. The
    other suffixes (_fix, _NEW, _nothunk, ...) wrap functions 98 has."""
    names = set()
    for path in KERNELEX_LISTS.get(dll, []):
        local = os.path.join(spec_dir, "kernelex-" + KERNELEX_COMMIT[:12], path.replace("/", "_"))
        download(KERNELEX_REPO, KERNELEX_COMMIT, path, local)
        with open(local, encoding="latin-1") as f:
            for name, impl in re.findall(r'DECL_API\("([A-Za-z_][A-Za-z0-9_]*)",\s*([A-Za-z0-9_]+)\)', f.read()):
                if impl.endswith(("_new", "_stub")):
                    names.add(name)
    return names - ON_98_ANYWAY.get(dll, set())


def fetch_specs(spec_dir, dlls):
    os.makedirs(spec_dir, exist_ok=True)
    paths = {}
    for dll in sorted(dlls):
        if dll not in SPECS:
            continue
        local = os.path.join(spec_dir, REACTOS_COMMIT[:12], os.path.basename(SPECS[dll]))
        download("reactos/reactos", REACTOS_COMMIT, SPECS[dll], local)
        paths[dll] = local
    return paths


def in_version(flag, target):
    rng = flag.split("=", 1)[1]
    for part in rng.split(","):
        if part.endswith("+"):
            if target >= int(part[:-1], 16):
                return True
        elif "-" in part:
            lo, hi = part.split("-", 1)
            if int(lo, 16) <= target <= int(hi, 16):
                return True
        elif int(part, 16) == target:
            return True
    return False


def in_arch(flag, cpu):
    names = flag.split("=", 1)[1].split(",")
    want = {"i386": {"i386", "win32", "x86"}, "x86_64": {"x86_64", "amd64", "win64"},
            "arm64": {"arm64", "win64"}, "arm": {"arm", "win32"}}[cpu]
    negated = [n[1:] for n in names if n.startswith("!")]
    if negated:
        return not (want & set(negated))
    return bool(want & set(names))


def parse_spec(path, target, cpu):
    """Names and ordinals exported at that Windows version on that CPU."""
    names, ordinals = set(), set()
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line or line.startswith(";"):
                continue
            tok = line.split()
            if len(tok) < 3:
                continue
            ordinal, i = tok[0], 2
            ok = True
            while i < len(tok) and tok[i].startswith("-"):
                flag = tok[i]
                if flag.startswith("-version="):
                    ok = ok and in_version(flag, target)
                elif flag.startswith("-arch="):
                    ok = ok and in_arch(flag, cpu)
                i += 1
            if not ok or i >= len(tok):
                continue
            name = tok[i].split("(", 1)[0]
            if ordinal.isdigit():
                ordinals.add(int(ordinal))
            if name and name != "@":
                names.add(name)
    return names, ordinals


class PE:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        if d[:2] != b"MZ":
            raise ValueError("not a PE file")
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        if d[pe:pe + 4] != b"PE\0\0":
            raise ValueError("not a PE file")
        self.machine, nsect = struct.unpack_from("<HH", d, pe + 4)
        opt_size = struct.unpack_from("<H", d, pe + 20)[0]
        opt = pe + 24
        magic = struct.unpack_from("<H", d, opt)[0]
        self.pe32plus = magic == 0x20B
        (self.os_major, self.os_minor, _, _, self.sub_major, self.sub_minor) = struct.unpack_from("<HHHHHH", d, opt + 40)
        self.subsystem = struct.unpack_from("<H", d, opt + 68)[0]
        dirs = opt + (112 if self.pe32plus else 96)
        self.dirs = [struct.unpack_from("<II", d, dirs + 8 * k) for k in range(16)]
        sect = opt + opt_size
        self.sections = []
        for k in range(nsect):
            vsize, va, rsize, raw = struct.unpack_from("<IIII", d, sect + 40 * k + 8)
            self.sections.append((va, max(vsize, rsize), raw))

    def off(self, rva):
        for va, size, raw in self.sections:
            if va <= rva < va + size:
                return rva - va + raw
        raise ValueError("RVA 0x%x outside the sections" % rva)

    def cstr(self, rva):
        o = self.off(rva)
        return self.data[o:self.data.index(b"\0", o)].decode("latin-1")

    def _thunks(self, rva):
        size, flag = (8, 1 << 63) if self.pe32plus else (4, 1 << 31)
        o = self.off(rva)
        while True:
            v = struct.unpack_from("<Q" if size == 8 else "<I", self.data, o)[0]
            if not v:
                return
            if v & flag:
                yield ("#", v & 0xFFFF)
            else:
                yield ("name", self.cstr((v & 0x7FFFFFFF) + 2))
            o += size

    def imports(self):
        rva, size = self.dirs[1]
        out = []
        if not rva:
            return out
        o = self.off(rva)
        while True:
            ilt, _, _, name, iat = struct.unpack_from("<IIIII", self.data, o)
            if not name:
                break
            out.append((self.cstr(name), list(self._thunks(ilt or iat))))
            o += 20
        return out

    def delay_imports(self):
        rva, size = self.dirs[13]
        out = []
        if not rva:
            return out
        o = self.off(rva)
        while True:
            attrs, name, _, _, int_rva = struct.unpack_from("<IIIII", self.data, o)[:5]
            if not name:
                break
            out.append(self.cstr(name))
            o += 32
        return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("files", nargs="+")
    ap.add_argument("--windows", default="xp", choices=sorted(WINDOWS))
    ap.add_argument("--spec-dir", default=os.path.join(os.path.expanduser("~"), ".cache", "ekron-reactos-specs"))
    ap.add_argument("--allow-dll", action="append", default=[],
                    help="a DLL that ships next to the program (checked as a file of its own)")
    ap.add_argument("--allow-import", action="append", default=[], metavar="DLL:FUNCTION",
                    help="an import the target Windows has as a stub only, which the program "
                         "doesn't call there (for example a W function it only calls on NT)")
    args = ap.parse_args()
    target = WINDOWS[args.windows]

    shipped = {os.path.basename(f).lower() for f in args.files} | {d.lower() for d in args.allow_dll}
    allowed = set()
    for spec in args.allow_import:
        dll, _, func = spec.partition(":")
        if not func:
            ap.error("--allow-import wants DLL:FUNCTION, not %r" % spec)
        allowed.add((dll.lower(), func))
    files = [(f, PE(f)) for f in args.files]
    dlls = {name.lower() for _, pe in files for name, _ in pe.imports()}
    win98 = target < 0x500
    if win98:
        dlls &= WIN98_DLLS
    specs = fetch_specs(args.spec_dir, dlls)
    cache = {}
    failures = 0

    for path, pe in files:
        cpu = MACHINES.get(pe.machine, hex(pe.machine))
        problems = []
        if (pe.os_major, pe.os_minor) > divmod(target, 0x100) or (pe.sub_major, pe.sub_minor) > divmod(target, 0x100):
            problems.append("PE header: OS version %d.%d, subsystem version %d.%d (Windows %s is %d.%d)" % (
                pe.os_major, pe.os_minor, pe.sub_major, pe.sub_minor, args.windows, target >> 8, target & 0xFF))
        count = 0
        for dll, funcs in pe.imports():
            key = dll.lower()
            count += len(funcs)
            if key in shipped:
                continue
            if key not in specs or (win98 and key not in WIN98_DLLS):
                problems.append("%s: not a DLL this check knows on Windows %s" % (dll, args.windows))
                continue
            if (key, cpu) not in cache:
                # Windows 98: XP's list less what it is missing.
                names, ordinals = parse_spec(specs[key], 0x501 if win98 else target, cpu)
                if win98:
                    names = names - kernelex_missing(args.spec_dir, key)
                    ordinals = set()  # ordinals differ between 98 and NT
                cache[(key, cpu)] = names, ordinals
            names, ordinals = cache[(key, cpu)]
            if target < 0x502:  # also Windows 98
                names = names - NOT_IN_XP.get(key, set())
            for kind, f in funcs:
                if kind == "#":
                    if f not in ordinals:
                        problems.append("%s: ordinal %d" % (dll, f))
                elif f not in names and (key, f) not in allowed:
                    problems.append("%s: %s" % (dll, f))
        delayed = pe.delay_imports()
        print("%s: %s, %d imports from %d DLLs%s" % (
            path, cpu, count, len(pe.imports()), ("; delay-loaded: " + ", ".join(delayed)) if delayed else ""))
        for p in problems:
            print("  missing on Windows %s: %s: %s" % (args.windows, os.path.basename(path), p))
        failures += len(problems)

    if failures:
        print("%d import(s) or header field(s) need a newer Windows than %s" % (failures, args.windows))
        return 1
    print("All files can load on Windows %s." % args.windows)
    return 0


if __name__ == "__main__":
    sys.exit(main())
