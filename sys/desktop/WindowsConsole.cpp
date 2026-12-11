#include "WindowsConsole.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <iostream>

namespace ekron::desktop {

namespace {

bool usable(DWORD which) {
    const HANDLE h = GetStdHandle(which);
    return h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN;
}

void logToFile(bool out, bool err) {
    char path[MAX_PATH + 32] = {};
    DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    while (n > 0 && path[n - 1] != '\\' && path[n - 1] != '/') --n;
    std::strcpy(path + n, "ekron-realms.log");
    if (FILE *f = std::fopen(path, "w")) std::fclose(f); // a new log each run
    // both in append mode, unbuffered: the lines stay in order and a crash
    // loses none
    if (!out && std::freopen(path, "a", stdout)) std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (!err && std::freopen(path, "a", stderr)) std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::cout.clear();
    std::cerr.clear();
    std::clog.clear();
}

} // namespace

void attachParentConsole() {
    const bool out = usable(STD_OUTPUT_HANDLE), err = usable(STD_ERROR_HANDLE);
    if (out && err) return; // redirected, or already a console program
    // AttachConsole came with Windows XP, so it is looked up. Without it
    // (Windows 98, ME, 2000) the output goes to ekron-realms.log next to the
    // program instead.
    typedef BOOL(WINAPI * AttachConsoleFn)(DWORD);
    const auto attach = reinterpret_cast<AttachConsoleFn>(
        reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "AttachConsole")));
    if (!attach) {
        logToFile(out, err);
        return;
    }
    if (!attach(DWORD(-1))) return; // ATTACH_PARENT_PROCESS; from Explorer: no console
#ifdef _MSC_VER
    FILE *f = nullptr;
    if (!out) freopen_s(&f, "CONOUT$", "w", stdout);
    if (!err) freopen_s(&f, "CONOUT$", "w", stderr);
#else
    // freopen_s is not in Windows XP's msvcrt.dll, which MinGW links against.
    if (!out) std::freopen("CONOUT$", "w", stdout);
    if (!err) std::freopen("CONOUT$", "w", stderr);
#endif
    std::cout.clear();
    std::cerr.clear();
    std::clog.clear();
}

} // namespace ekron::desktop
