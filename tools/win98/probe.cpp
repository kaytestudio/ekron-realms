// Checks the Windows 9x toolchain (tools/docker/windows-98.Dockerfile) with
// what the game needs from it: C++17, exceptions across functions, iostream,
// the clock, a thread with a critical section, files with the ANSI API and
// opengl32.dll. tools/build_windows_98.sh builds it, checks its imports for
// Windows 98 and runs it under Wine; the zip has it too, as a first test on
// a real Windows 98 machine.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace {

CRITICAL_SECTION g_lock;
long g_counter = 0;

DWORD WINAPI worker(LPVOID arg)
{
    const int n = *static_cast<int*>(arg);
    for (int i = 0; i < n; ++i) {
        EnterCriticalSection(&g_lock);
        ++g_counter;
        LeaveCriticalSection(&g_lock);
    }
    return 0;
}

std::optional<int> parse(const std::string& s)
{
    if (s.empty())
        throw std::invalid_argument("empty");
    std::istringstream in(s);
    int v = 0;
    if (!(in >> v))
        return std::nullopt;
    return v;
}

int failures = 0;

void check(bool ok, const char* what)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << '\n';
    if (!ok)
        ++failures;
}

} // namespace

int main()
{
    OSVERSIONINFOA ver = {};
    ver.dwOSVersionInfoSize = sizeof(ver);
    GetVersionExA(&ver);
    std::cout << "Ekron Realms Windows 9x probe: Windows " << ver.dwMajorVersion << '.' << ver.dwMinorVersion
              << (ver.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS ? " (9x)" : " (NT)") << '\n';

    // C++17 and the library
    std::map<std::string, std::variant<int, std::string>> m{{"a", 1}, {"b", std::string("two")}};
    check(std::get<int>(m["a"]) == 1 && std::get<std::string>(m["b"]) == "two", "map, variant, string");
    check(parse("42").value_or(0) == 42 && !parse("x"), "optional, istringstream");

    // exceptions
    bool caught = false;
    try {
        parse("");
    } catch (const std::exception& e) {
        caught = std::string(e.what()) == "empty";
    }
    check(caught, "exceptions");

    // clock
    const auto t0 = std::chrono::steady_clock::now();
    Sleep(20);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    check(ms >= 10 && ms < 2000, "steady_clock");

    // threads
    InitializeCriticalSection(&g_lock);
    int n = 100000;
    HANDLE threads[2];
    for (HANDLE& h : threads)
        h = CreateThread(nullptr, 0, worker, &n, 0, nullptr);
    WaitForMultipleObjects(2, threads, TRUE, INFINITE);
    for (HANDLE h : threads)
        CloseHandle(h);
    DeleteCriticalSection(&g_lock);
    check(g_counter == 2 * n, "CreateThread, critical section");

    // files
    char dir[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, dir);
    const std::string path = std::string(dir) + "ekron98.tmp";
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
        std::fputs("realms", f);
        std::fclose(f);
    }
    char buf[16] = {};
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        std::fread(buf, 1, sizeof(buf) - 1, f);
        std::fclose(f);
    }
    WIN32_FILE_ATTRIBUTE_DATA attr = {};
    const bool stat = GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &attr) && attr.nFileSizeLow == 6;
    DeleteFileA(path.c_str());
    check(std::string(buf) == "realms" && stat, "fopen, GetFileAttributesExA");

    // OpenGL
    HMODULE gl = LoadLibraryA("opengl32.dll");
    check(gl && GetProcAddress(gl, "wglCreateContext") && GetProcAddress(gl, "glBegin"), "opengl32.dll");

    std::cout << (failures ? "probe FAILED" : "probe ok") << std::endl;
    return failures ? 1 : 0;
}
