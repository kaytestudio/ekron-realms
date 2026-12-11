#!/usr/bin/env python3
"""Patch the Free Pascal 3.2.2 RTL sources for Windows 95/98/ME.

Used by build_fpc_cross.sh when FPC_WIN98=1 (windows-98.Dockerfile), which
also builds the RTL with -dSUPPORT_WIN95 (TryEnterCriticalSection looked up
at run time, with the RTL's own fallback for 9x). On top of that:

- OpenThread (Windows ME and 2000 on) is looked up at run time as well; the
  RTL only uses it to name threads, which needs Windows 10 anyway. Without
  this realms_core.dll and realms_game.dll don't load on 98.
- CreateFileW and LoadLibraryW are stubs on 98 that fail with
  ERROR_CALL_NOT_IMPLEMENTED: when they do, Assign/Reset/Rewrite,
  FileOpen/FileCreate and LoadLibrary retry with CreateFileA/LoadLibraryA
  and the name in the ANSI code page.
- FormatMessageW (SysErrorMessage) and CharUpperBuffW/CharLowerBuffW
  (UnicodeUpperCase and friends) fall back to FormatMessageA and to ASCII.

The RTL already handles GetLocaleInfoW and CompareStringW failing on 9x.
On NT nothing changes: the W function works and is used.

    patch_fpc_win98.py <FPC source folder>
"""
import sys
from pathlib import Path

ERR = "120"  # ERROR_CALL_NOT_IMPLEMENTED


def patch(path, pairs):
    raw = path.read_bytes()
    crlf = b"\r\n" in raw
    text = raw.decode("latin-1").replace("\r\n", "\n")
    for old, new in pairs:
        n = text.count(old)
        if n != 1:
            sys.exit(f"{path}: expected one match, found {n}:\n{old}")
        text = text.replace(old, new)
    if crlf:
        text = text.replace("\n", "\r\n")
    path.write_bytes(text.encode("latin-1"))
    print(f"patched {path}")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    win = Path(sys.argv[1]) / "rtl" / "win"

    patch(win / "systhrd.inc", [
        ("function WinOpenThread(dwDesiredAccess: DWord; bInheritHandle: Boolean; dwThreadId: DWord): THandle; "
         "stdcall; external KernelDLL name 'OpenThread';\n",
         "{ Windows 9x: OpenThread is looked up at run time (Windows ME and 2000 on) }\n"
         "type\n"
         "  TWinOpenThread = function(dwDesiredAccess: DWord; bInheritHandle: Boolean; dwThreadId: DWord): THandle; stdcall;\n"
         "var\n"
         "  WinOpenThread: TWinOpenThread;\n"),
        ("        thrdhandle:=WinOpenThread($0400, False, threadHandle);\n",
         "        if not assigned(WinOpenThread) then\n"
         "          exit;\n"
         "        thrdhandle:=WinOpenThread($0400, False, threadHandle);\n"),
        ("    WinSetThreadDescription:=TSetThreadDescription(WinGetProcAddress(KernelHandle, 'SetThreadDescription'));\n",
         "    WinSetThreadDescription:=TSetThreadDescription(WinGetProcAddress(KernelHandle, 'SetThreadDescription'));\n"
         "    WinOpenThread:=TWinOpenThread(WinGetProcAddress(KernelHandle, 'OpenThread'));\n"),
    ])

    patch(win / "sysos.inc", [
        ("   function FormatMessageW(dwFlags:DWORD;",
         "   { Windows 9x: the A functions behind the W stubs (sysfile.inc, sysdl.inc) }\n"
         "   function Win9xCreateFileA(lpFileName:pchar; dwDesiredAccess:DWORD; dwShareMode:DWORD;\n"
         "                       lpSecurityAttributes:PSECURITYATTRIBUTES; dwCreationDisposition:DWORD;\n"
         "                       dwFlagsAndAttributes:DWORD; hTemplateFile:DWORD):THandle;\n"
         "     stdcall;external KernelDLL name 'CreateFileA';\n"
         "   function Win9xLoadLibraryA(lpLibFileName:pchar):THandle; stdcall; external KernelDLL name 'LoadLibraryA';\n"
         "   function Win9xWideCharToMultiByte(CodePage:DWORD; dwFlags:DWORD; lpWideCharStr:pointer; cchWideChar:longint;\n"
         "                       lpMultiByteStr:pchar; cchMultiByte:longint; lpDefaultChar:pchar; lpUsedDefaultChar:pointer):longint;\n"
         "     stdcall; external KernelDLL name 'WideCharToMultiByte';\n"
         "\n"
         "   function Win9xCreateFile(lpFileName:pointer; dwDesiredAccess:DWORD; dwShareMode:DWORD;\n"
         "                       lpSecurityAttributes:PSECURITYATTRIBUTES; dwCreationDisposition:DWORD;\n"
         "                       dwFlagsAndAttributes:DWORD; hTemplateFile:DWORD):THandle;\n"
         "   var\n"
         "     buf: array[0..1023] of char;\n"
         "   begin\n"
         "     if Win9xWideCharToMultiByte(0, 0, lpFileName, -1, @buf[0], sizeof(buf), nil, nil)=0 then\n"
         "       buf[0]:=#0;\n"
         "     Win9xCreateFile:=Win9xCreateFileA(@buf[0], dwDesiredAccess, dwShareMode, lpSecurityAttributes,\n"
         "                                       dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);\n"
         "   end;\n"
         "\n"
         "   function FormatMessageW(dwFlags:DWORD;"),
    ])

    patch(win / "sysfile.inc", [
        ("  filerec(f).handle:=CreateFileW(p,oflags,shflags,@security,cd,FILE_ATTRIBUTE_NORMAL,0);\n",
         "  filerec(f).handle:=CreateFileW(p,oflags,shflags,@security,cd,FILE_ATTRIBUTE_NORMAL,0);\n"
         "  { Windows 9x: CreateFileW is a stub }\n"
         f"  if (filerec(f).handle=UnusedHandle) and (GetLastError={ERR}) then\n"
         "    filerec(f).handle:=Win9xCreateFile(p,oflags,shflags,@security,cd,FILE_ATTRIBUTE_NORMAL,0);\n"),
    ])

    patch(win / "sysdl.inc", [
        ("  Result:=WinLoadLibraryW(PWideChar(Name));\n",
         "  Result:=WinLoadLibraryW(PWideChar(Name));\n"
         f"  if (Result=0) and (GetLastError={ERR}) then // Windows 9x: LoadLibraryW is a stub\n"
         "    Result:=Win9xLoadLibraryA(PChar(AnsiString(Name)));\n"),
        ("  Result:=WinLoadLibraryW(PWideChar(UnicodeString(Name)));\n",
         "  Result:=WinLoadLibraryW(PWideChar(UnicodeString(Name)));\n"
         f"  if (Result=0) and (GetLastError={ERR}) then // Windows 9x: LoadLibraryW is a stub\n"
         "    Result:=Win9xLoadLibraryA(PChar(Name));\n"),
    ])

    case_helper = (
        "\n"
        "{ Windows 9x: CharUpperBuffW/CharLowerBuffW are stubs that return 0 }\n"
        "procedure Win9xCaseAscii(p: PWideChar; len: SizeInt; upper: boolean);\n"
        "  var\n"
        "    i: SizeInt;\n"
        "  begin\n"
        "    for i:=0 to len-1 do\n"
        "      if upper and (ord(p[i])>=97) and (ord(p[i])<=122) then\n"
        "        p[i]:=WideChar(ord(p[i])-32)\n"
        "      else if not upper and (ord(p[i])>=65) and (ord(p[i])<=90) then\n"
        "        p[i]:=WideChar(ord(p[i])+32);\n"
        "  end;\n"
    )
    syswin = win / "syswin.inc"
    raw = syswin.read_bytes()
    text = raw.decode("latin-1").replace("\r\n", "\n")
    for fn, up in (("CharUpperBuff", "true"), ("CharLowerBuff", "false")):
        call = f"      {fn}(LPWSTR(result),length(result));\n"
        n = text.count(call)
        if n != 2:
            sys.exit(f"{syswin}: expected two {fn} calls, found {n}")
        text = text.replace(call, f"      if {fn}(LPWSTR(result),length(result))=0 then\n"
                                  f"        Win9xCaseAscii(PWideChar(result),length(result),{up});\n")
    if b"\r\n" in raw:
        text = text.replace("\n", "\r\n")
    syswin.write_bytes(text.encode("latin-1"))
    patch(syswin, [
        ("    stdcall; external 'user32' name 'CharLowerBuffW';\n",
         "    stdcall; external 'user32' name 'CharLowerBuffW';\n" + case_helper),
    ])

    patch(win / "sysutils.pp", [
        ("Function FileOpen (Const FileName : unicodestring; Mode : Integer) : THandle;\n",
         "{ Windows 9x: CreateFileW is a stub there, use the ANSI name }\n"
         "function Win9xCreateFileW(const FileName: UnicodeString; Access, Share: DWORD; Sec: pointer;\n"
         "  Disposition, Attributes: DWORD; Template: THandle): THandle;\n"
         "var\n"
         "  A: AnsiString;\n"
         "begin\n"
         "  Result:=CreateFileW(PWideChar(FileName),Access,Share,Sec,Disposition,Attributes,Template);\n"
         "  if (Result=INVALID_HANDLE_VALUE) and (GetLastError=ERROR_CALL_NOT_IMPLEMENTED) then\n"
         "    begin\n"
         "      A:=AnsiString(FileName);\n"
         "      Result:=CreateFileA(PAnsiChar(A),Access,Share,Sec,Disposition,Attributes,Template);\n"
         "    end;\n"
         "end;\n"
         "\n"
         "Function FileOpen (Const FileName : unicodestring; Mode : Integer) : THandle;\n"),
        ("  result := CreateFileW(PWideChar(FileName), dword(AccessMode[Mode and 3]),",
         "  result := Win9xCreateFileW(FileName, dword(AccessMode[Mode and 3]),"),
        ("  Result := CreateFileW(PwideChar(FileName), GENERIC_READ or GENERIC_WRITE,",
         "  Result := Win9xCreateFileW(FileName, GENERIC_READ or GENERIC_WRITE,"),
        ("  MsgBuffer: unicodestring;\n  len: longint;\nbegin\n  SetLength(MsgBuffer, MaxMsgSize);\n",
         "  MsgBuffer: unicodestring;\n  AnsiMsg: AnsiString;\n  len: longint;\nbegin\n"
         "  SetLength(MsgBuffer, MaxMsgSize);\n"),
        ("  // Remove trailing #13#10\n",
         "  if (len = 0) and (GetLastError = ERROR_CALL_NOT_IMPLEMENTED) then { Windows 9x }\n"
         "    begin\n"
         "      SetLength(AnsiMsg, MaxMsgSize);\n"
         "      len := FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, nil, ErrorCode,\n"
         "                            MakeLangId(LANG_NEUTRAL, SUBLANG_DEFAULT),\n"
         "                            PAnsiChar(AnsiMsg), MaxMsgSize, nil);\n"
         "      SetLength(AnsiMsg, len);\n"
         "      MsgBuffer := UnicodeString(AnsiMsg);\n"
         "      len := Length(MsgBuffer);\n"
         "    end;\n"
         "  // Remove trailing #13#10\n"),
    ])


if __name__ == "__main__":
    main()
