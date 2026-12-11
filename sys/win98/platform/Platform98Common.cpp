// What both Windows 9x backends share (see Platform98.h). Only functions
// that Windows 95/98 have, or ones looked up at run time.
#include "Platform98.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstring>
#include <string>

namespace ekron98 {

std::string basePath() {
    char buf[MAX_PATH + 1] = {};
    const DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::string path(buf, n);
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

// %APPDATA%\org\app\ as SDL2 makes it. SHGetSpecialFolderPathA comes with
// Internet Explorer 4 (in Windows 98, not in the first Windows 95); without
// it, or without a profile folder, the settings go next to the program.
std::string prefPath(const char *org, const char *app) {
    std::string root;
    if (HMODULE shell = LoadLibraryA("shell32.dll")) {
        typedef BOOL(WINAPI * GetFolder)(HWND, LPSTR, int, BOOL);
        auto get = reinterpret_cast<GetFolder>(reinterpret_cast<void *>(GetProcAddress(shell, "SHGetSpecialFolderPathA")));
        char buf[MAX_PATH + 1] = {};
        const int csidlAppData = 0x001a; // CSIDL_APPDATA
        if (get && get(nullptr, buf, csidlAppData, TRUE) && buf[0]) root = buf;
        FreeLibrary(shell);
    }
    if (root.empty()) {
        root = basePath();
        if (root.empty()) return {};
        root += "user";
    }
    if (root.back() != '\\') root += '\\';
    CreateDirectoryA(root.c_str(), nullptr);
    for (const char *part : {org, app}) {
        if (!part || !*part) continue;
        root += part;
        CreateDirectoryA(root.c_str(), nullptr);
        root += '\\';
    }
    const DWORD attr = GetFileAttributesA(root.c_str());
    if (attr == DWORD(-1) || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return {};
    return root;
}

std::string utf8ToAnsi(const char *utf8) {
    if (!utf8 || !*utf8) return {};
    const int wide = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (wide <= 0) return utf8; // no UTF-8 conversion (first Windows 95): as is
    std::wstring w(size_t(wide), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &w[0], wide);
    const int narrow = WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (narrow <= 0) return {};
    std::string out(size_t(narrow), '\0');
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, &out[0], narrow, nullptr, nullptr);
    out.resize(size_t(narrow - 1));
    return out;
}

std::string ansiToUtf8(const char *ansi, int length) {
    if (!ansi || length == 0) return {};
    const int wide = MultiByteToWideChar(CP_ACP, 0, ansi, length, nullptr, 0);
    if (wide <= 0) return {};
    std::wstring w(size_t(wide), L'\0');
    MultiByteToWideChar(CP_ACP, 0, ansi, length, &w[0], wide);
    const int narrow = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), wide, nullptr, 0, nullptr, nullptr);
    if (narrow <= 0) {
        // no UTF-8 conversion: keep ASCII only
        std::string out;
        for (wchar_t c : w)
            if (c > 0 && c < 0x80) out += char(c);
        return out;
    }
    std::string out(size_t(narrow), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), wide, &out[0], narrow, nullptr, nullptr);
    while (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

bool setClipboardText(const char *utf8) {
    const std::string text = utf8ToAnsi(utf8);
    if (!OpenClipboard(nullptr)) return false;
    bool ok = false;
    if (EmptyClipboard()) {
        if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1)) {
            if (void *p = GlobalLock(mem)) {
                std::memcpy(p, text.c_str(), text.size() + 1);
                GlobalUnlock(mem);
                ok = SetClipboardData(CF_TEXT, mem) != nullptr;
            }
            if (!ok) GlobalFree(mem);
        }
    }
    CloseClipboard();
    return ok;
}

int displayRefreshRate() {
    DEVMODEA mode;
    std::memset(&mode, 0, sizeof mode);
    mode.dmSize = sizeof mode;
    if (!EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &mode)) return 0;
    // 0 and 1 mean "the hardware default"
    return mode.dmDisplayFrequency > 1 ? int(mode.dmDisplayFrequency) : 0;
}

const char *userLanguage() {
    switch (PRIMARYLANGID(GetUserDefaultLangID())) {
    case LANG_ENGLISH: return "en";
    case LANG_SPANISH: return "es";
    case LANG_PORTUGUESE: return "pt";
    case LANG_RUSSIAN: return "ru";
    default: return "";
    }
}

bool borderlessFullscreen(void *handle, bool on) {
    static LONG savedStyle = 0;
    static RECT savedRect = {};
    static bool saved = false;
    HWND hwnd = static_cast<HWND>(handle);
    if (!hwnd) return false;
    if (on) {
        if (!saved) {
            savedStyle = GetWindowLongA(hwnd, GWL_STYLE);
            GetWindowRect(hwnd, &savedRect);
            saved = true;
        }
        SetWindowLongA(hwnd, GWL_STYLE, (savedStyle & ~LONG(WS_OVERLAPPEDWINDOW)) | LONG(WS_POPUP | WS_VISIBLE));
        return SetWindowPos(hwnd, HWND_TOP, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                            SWP_FRAMECHANGED | SWP_SHOWWINDOW) != 0;
    }
    if (!saved) return true;
    SetWindowLongA(hwnd, GWL_STYLE, savedStyle);
    saved = false;
    return SetWindowPos(hwnd, HWND_NOTOPMOST, savedRect.left, savedRect.top, savedRect.right - savedRect.left,
                        savedRect.bottom - savedRect.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW) != 0;
}

} // namespace ekron98
