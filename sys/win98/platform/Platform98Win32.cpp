// The own Win32 backend of Platform98.h: an ANSI window with a WGL context,
// keyboard and mouse from WM_* messages, sound through waveOut, joysticks
// through joyGetPosEx. Everything here is in Windows 95/98; opengl32.dll is
// loaded at run time so a machine without OpenGL gets a message instead of
// a loader error.
#include "Platform98.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

#include <cstring>
#include <deque>
#include <string>
#include <vector>

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif
#ifndef WHEEL_DELTA
#define WHEEL_DELTA 120
#endif

namespace ekron98 {

namespace {

const char kClassName[] = "EkronRealmsWindow";

HINSTANCE gInst = nullptr;
DWORD gStart = 0;
bool gClassRegistered = false;
HWND gHwnd = nullptr;
HDC gDc = nullptr;
HGLRC gRc = nullptr;
HMODULE gGl = nullptr;
std::deque<Event> gEvents;
bool gPumped = false;
bool gRelative = false;
bool gActive = true;
bool gMinimized = false;
int gMouseX = 0, gMouseY = 0;
int gWheel = 0;
UINT gButtonsDown = 0;

typedef HGLRC(WINAPI *CreateContextFn)(HDC);
typedef BOOL(WINAPI *MakeCurrentFn)(HDC, HGLRC);
typedef BOOL(WINAPI *DeleteContextFn)(HGLRC);
typedef PROC(WINAPI *GetProcFn)(LPCSTR);
CreateContextFn pCreateContext = nullptr;
MakeCurrentFn pMakeCurrent = nullptr;
DeleteContextFn pDeleteContext = nullptr;
GetProcFn pGetProc = nullptr;

void *symbol(HMODULE module, const char *name) {
    return reinterpret_cast<void *>(GetProcAddress(module, name));
}

void push(const Event &e) { gEvents.push_back(e); }

// The client area in screen coordinates, the cursor kept inside it while the
// game has the mouse.
RECT clientScreenRect() {
    RECT r = {};
    GetClientRect(gHwnd, &r);
    POINT tl = {r.left, r.top}, br = {r.right, r.bottom};
    ClientToScreen(gHwnd, &tl);
    ClientToScreen(gHwnd, &br);
    RECT out = {tl.x, tl.y, br.x, br.y};
    return out;
}
POINT clientCentre() {
    const RECT r = clientScreenRect();
    POINT p = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    return p;
}
void grab(bool on) {
    if (on && gHwnd) {
        const RECT r = clientScreenRect();
        ClipCursor(&r);
        const POINT c = clientCentre();
        SetCursorPos(c.x, c.y);
        SetCursor(nullptr);
    } else {
        ClipCursor(nullptr);
        SetCursor(LoadCursor(nullptr, IDC_ARROW));
    }
}

void mouseButton(int button, bool down) {
    Event e;
    e.type = down ? Event::MouseDown : Event::MouseUp;
    e.button = button;
    e.x = gMouseX;
    e.y = gMouseY;
    push(e);
    if (down) gButtonsDown |= 1u << button;
    else gButtonsDown &= ~(1u << button);
    if (!gRelative) {
        if (gButtonsDown) SetCapture(gHwnd);
        else ReleaseCapture();
    }
}

void key(WPARAM vk, LPARAM lp, bool down) {
    Event e;
    e.type = down ? Event::KeyDown : Event::KeyUp;
    e.scancode = scancodeFromSet1(unsigned(lp >> 16) & 0xFFu, ((lp >> 24) & 1) != 0);
    if (vk == VK_PAUSE) e.scancode = 72;            // SDL_SCANCODE_PAUSE
    if (vk == VK_NUMLOCK) e.scancode = 83;          // SDL_SCANCODE_NUMLOCKCLEAR
    if (e.scancode == 0) return;
    // letters follow the keyboard layout (what is printed on the key), the
    // rest are the US keys, as in SDL2
    if (vk >= 'A' && vk <= 'Z') e.keycode = int(vk - 'A' + 'a');
    e.repeat = down && ((lp >> 30) & 1) != 0;
    push(e);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: {
        Event e;
        e.type = Event::Quit;
        push(e);
        return 0;
    }
    case WM_ACTIVATE: {
        const bool active = LOWORD(wp) != WA_INACTIVE && !HIWORD(wp);
        if (!active && gActive) {
            Event e;
            e.type = Event::FocusLost;
            push(e);
            gButtonsDown = 0;
            if (gRelative) grab(false);
        } else if (active && !gActive && gRelative) {
            grab(true);
        }
        gActive = active;
        return 0;
    }
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            gMinimized = true;
            Event e;
            e.type = Event::Minimized;
            push(e);
        } else {
            if (gMinimized) {
                Event e;
                e.type = Event::Restored;
                push(e);
            }
            gMinimized = false;
            if (gRelative && gActive) grab(true);
        }
        return 0;
    case WM_MOVE:
        if (gRelative && gActive && !gMinimized) grab(true);
        return 0;
    case WM_SETCURSOR:
        if (gRelative && LOWORD(lp) == HTCLIENT) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_KEYMENU || (wp & 0xFFF0) == SC_SCREENSAVE || (wp & 0xFFF0) == SC_MONITORPOWER)
            return 0;
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        key(wp, lp, true);
        if (msg == WM_SYSKEYDOWN && wp == VK_F4) break; // Alt+F4 closes the window
        return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        key(wp, lp, false);
        return 0;
    case WM_CHAR: {
        const char c = char(wp & 0xFF);
        if (static_cast<unsigned char>(c) < 32 || c == 127) return 0;
        const std::string utf8 = ansiToUtf8(&c, 1);
        if (!utf8.empty() && utf8.size() < sizeof(Event::text)) {
            Event e;
            e.type = Event::Text;
            std::memcpy(e.text, utf8.c_str(), utf8.size() + 1);
            push(e);
        }
        return 0;
    }
    case WM_SYSCHAR:
        return 0;
    case WM_MOUSEMOVE:
        if (!gRelative) {
            const int x = short(LOWORD(lp)), y = short(HIWORD(lp));
            Event e;
            e.type = Event::MouseMove;
            e.x = x;
            e.y = y;
            e.xrel = x - gMouseX;
            e.yrel = y - gMouseY;
            gMouseX = x;
            gMouseY = y;
            push(e);
        }
        return 0;
    case WM_LBUTTONDOWN: mouseButton(1, true); return 0;
    case WM_LBUTTONUP: mouseButton(1, false); return 0;
    case WM_MBUTTONDOWN: mouseButton(2, true); return 0;
    case WM_MBUTTONUP: mouseButton(2, false); return 0;
    case WM_RBUTTONDOWN: mouseButton(3, true); return 0;
    case WM_RBUTTONUP: mouseButton(3, false); return 0;
    case WM_MOUSEWHEEL: {
        gWheel += short(HIWORD(wp));
        while (gWheel >= WHEEL_DELTA || gWheel <= -WHEEL_DELTA) {
            Event e;
            e.type = Event::Wheel;
            e.wheel = gWheel > 0 ? 1 : -1;
            gWheel -= e.wheel * WHEEL_DELTA;
            push(e);
        }
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

void pump() {
    MSG msg;
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            Event e;
            e.type = Event::Quit;
            push(e);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    // Relative mouse the Quake way: how far the cursor went from the centre
    // of the window since the last look, then back to the centre.
    if (gRelative && gActive && !gMinimized && gHwnd) {
        POINT p;
        if (GetCursorPos(&p)) {
            const POINT c = clientCentre();
            if (p.x != c.x || p.y != c.y) {
                Event e;
                e.type = Event::MouseMove;
                e.x = gMouseX;
                e.y = gMouseY;
                e.xrel = p.x - c.x;
                e.yrel = p.y - c.y;
                push(e);
                SetCursorPos(c.x, c.y);
            }
        }
    }
}

bool loadGl(std::string &error) {
    if (gGl) return true;
    gGl = LoadLibraryA("opengl32.dll");
    if (!gGl) {
        error = "OpenGL is not installed (opengl32.dll is missing)";
        return false;
    }
    pCreateContext = reinterpret_cast<CreateContextFn>(symbol(gGl, "wglCreateContext"));
    pMakeCurrent = reinterpret_cast<MakeCurrentFn>(symbol(gGl, "wglMakeCurrent"));
    pDeleteContext = reinterpret_cast<DeleteContextFn>(symbol(gGl, "wglDeleteContext"));
    pGetProc = reinterpret_cast<GetProcFn>(symbol(gGl, "wglGetProcAddress"));
    if (!pCreateContext || !pMakeCurrent || !pDeleteContext || !pGetProc) {
        error = "opengl32.dll has no WGL functions";
        FreeLibrary(gGl);
        gGl = nullptr;
        return false;
    }
    return true;
}

// ---- waveOut ----
struct Wave {
    HWAVEOUT device = nullptr;
    HANDLE event = nullptr;
    HANDLE thread = nullptr;
    volatile LONG stop = 0;
    volatile LONG paused = 1;
    CRITICAL_SECTION lock;
    bool lockReady = false;
    static const int kBuffers = 4;
    WAVEHDR header[kBuffers];
    bool queued[kBuffers] = {};
    std::vector<int16_t> data[kBuffers];
    AudioFill fill = nullptr;
    void *user = nullptr;
    int channels = 2, frames = 1024;
};
Wave gWave;

DWORD WINAPI waveThread(LPVOID) {
    while (!gWave.stop) {
        for (int i = 0; i < Wave::kBuffers; ++i) {
            WAVEHDR &h = gWave.header[i];
            if (gWave.queued[i] && !(h.dwFlags & WHDR_DONE)) continue;
            auto *out = reinterpret_cast<int16_t *>(h.lpData);
            if (gWave.paused) {
                std::memset(out, 0, h.dwBufferLength);
            } else {
                EnterCriticalSection(&gWave.lock);
                gWave.fill(gWave.user, out, gWave.frames);
                LeaveCriticalSection(&gWave.lock);
            }
            gWave.queued[i] = waveOutWrite(gWave.device, &h, sizeof h) == MMSYSERR_NOERROR;
        }
        WaitForSingleObject(gWave.event, 100);
    }
    return 0;
}

// ---- joysticks ----
struct PadInfo {
    bool known = false;
    JOYCAPSA caps;
    char name[64] = {};
};
PadInfo gPadInfo[16];

int axisValue(DWORD pos, UINT lo, UINT hi) {
    if (hi <= lo) return 0;
    const double t = (double(pos) - double(lo)) / (double(hi) - double(lo));
    int v = int(t * 65535.0) - 32768;
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    return v;
}

} // namespace

const char *backendName() { return "Win32"; }

bool init(std::string &) {
    gInst = GetModuleHandleA(nullptr);
    timeBeginPeriod(1);
    gStart = timeGetTime();
    return true;
}

void quit() {
    closeAudio();
    closeWindow();
    if (gGl) {
        FreeLibrary(gGl);
        gGl = nullptr;
    }
    timeEndPeriod(1);
}

bool openWindow(const char *titleUtf8, int w, int h, bool resizable, int depthBits, std::string &error) {
    if (gHwnd) {
        error = "only one window";
        return false;
    }
    if (!loadGl(error)) return false;
    if (!gClassRegistered) {
        WNDCLASSA wc;
        std::memset(&wc, 0, sizeof wc);
        wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = windowProc;
        wc.hInstance = gInst;
        wc.hIcon = LoadIconA(gInst, MAKEINTRESOURCEA(1));
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        if (!RegisterClassA(&wc)) {
            error = "RegisterClass failed";
            return false;
        }
        gClassRegistered = true;
    }
    DWORD style = WS_OVERLAPPEDWINDOW;
    if (!resizable) style &= ~DWORD(WS_THICKFRAME | WS_MAXIMIZEBOX);
    // fit the screen: 1280x720 is more than many 98 desktops
    const int screenW = GetSystemMetrics(SM_CXSCREEN), screenH = GetSystemMetrics(SM_CYSCREEN);
    while ((w > screenW - 32 || h > screenH - 64) && w > 320) {
        w = w * 4 / 5;
        h = h * 4 / 5;
    }
    RECT r = {0, 0, w, h};
    AdjustWindowRect(&r, style, FALSE);
    const int ow = r.right - r.left, oh = r.bottom - r.top;
    const int x = screenW > ow ? (screenW - ow) / 2 : 0, y = screenH > oh ? (screenH - oh) / 2 : 0;
    const std::string title = utf8ToAnsi(titleUtf8);
    gHwnd = CreateWindowExA(0, kClassName, title.c_str(), style, x, y, ow, oh, nullptr, nullptr, gInst, nullptr);
    if (!gHwnd) {
        error = "CreateWindowEx failed";
        return false;
    }
    gDc = GetDC(gHwnd);
    PIXELFORMATDESCRIPTOR pfd;
    std::memset(&pfd, 0, sizeof pfd);
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = BYTE(depthBits > 0 ? depthBits : 16);
    pfd.iLayerType = PFD_MAIN_PLANE;
    const int format = ChoosePixelFormat(gDc, &pfd);
    if (format == 0 || !SetPixelFormat(gDc, format, &pfd)) {
        error = "no OpenGL pixel format for this display";
        closeWindow();
        return false;
    }
    gRc = pCreateContext(gDc);
    if (!gRc || !pMakeCurrent(gDc, gRc)) {
        error = "wglCreateContext failed";
        closeWindow();
        return false;
    }
    ShowWindow(gHwnd, SW_SHOW);
    UpdateWindow(gHwnd);
    SetForegroundWindow(gHwnd);
    SetFocus(gHwnd);
    gActive = true;
    gMinimized = false;
    return true;
}

void closeWindow() {
    if (gRelative) grab(false);
    gRelative = false;
    if (gRc) {
        pMakeCurrent(nullptr, nullptr);
        pDeleteContext(gRc);
        gRc = nullptr;
    }
    if (gDc) {
        ReleaseDC(gHwnd, gDc);
        gDc = nullptr;
    }
    if (gHwnd) {
        DestroyWindow(gHwnd);
        gHwnd = nullptr;
        pump();
    }
    gEvents.clear();
}

void setTitle(const char *titleUtf8) {
    if (gHwnd) SetWindowTextA(gHwnd, utf8ToAnsi(titleUtf8).c_str());
}

void clientSize(int &w, int &h) {
    RECT r = {};
    if (gHwnd) GetClientRect(gHwnd, &r);
    w = r.right - r.left;
    h = r.bottom - r.top;
}

bool setFullscreen(bool on) {
    const bool ok = borderlessFullscreen(gHwnd, on);
    if (gRelative && gActive) grab(true);
    return ok;
}

bool poll(Event &e) {
    if (gEvents.empty()) {
        if (gPumped) {
            gPumped = false;
            return false;
        }
        pump();
        gPumped = true;
    }
    if (gEvents.empty()) {
        gPumped = false;
        return false;
    }
    e = gEvents.front();
    gEvents.pop_front();
    return true;
}

void setRelativeMouse(bool on) {
    if (on == gRelative) return;
    gRelative = on;
    if (on) ReleaseCapture();
    grab(on && gActive);
}

void *glProc(const char *name) {
    if (!gGl || !name) return nullptr;
    void *p = reinterpret_cast<void *>(pGetProc(name));
    // some drivers answer 1, 2, 3 or -1 for "no such function"
    const intptr_t v = reinterpret_cast<intptr_t>(p);
    if (v == 0 || v == 1 || v == 2 || v == 3 || v == -1) p = symbol(gGl, name); // OpenGL 1.1 itself
    return p;
}

void swapBuffers() {
    if (gDc) SwapBuffers(gDc);
}

bool setSwapInterval(int interval) {
    typedef BOOL(WINAPI * SwapIntervalFn)(int);
    auto fn = reinterpret_cast<SwapIntervalFn>(glProc("wglSwapIntervalEXT"));
    return fn && fn(interval);
}

uint32_t ticks() { return timeGetTime() - gStart; }
void delay(uint32_t ms) { Sleep(ms); }

bool openAudio(AudioFormat &format, AudioFill fill, void *user, std::string &error) {
    closeAudio();
    gWave.event = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    if (!gWave.event) {
        error = "CreateEvent failed";
        return false;
    }
    const int rates[] = {format.freq, 44100, 22050};
    WAVEFORMATEX wf;
    MMRESULT rc = MMSYSERR_ERROR;
    for (int rate : rates) {
        if (rate <= 0) continue;
        std::memset(&wf, 0, sizeof wf);
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = 2;
        wf.nSamplesPerSec = DWORD(rate);
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = WORD(wf.nChannels * wf.wBitsPerSample / 8);
        wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;
        rc = waveOutOpen(&gWave.device, WAVE_MAPPER, &wf, reinterpret_cast<DWORD_PTR>(gWave.event), 0,
                         CALLBACK_EVENT);
        if (rc == MMSYSERR_NOERROR) break;
    }
    if (rc != MMSYSERR_NOERROR) {
        error = "no waveOut device for 16-bit stereo";
        CloseHandle(gWave.event);
        gWave.event = nullptr;
        gWave.device = nullptr;
        return false;
    }
    InitializeCriticalSection(&gWave.lock);
    gWave.lockReady = true;
    gWave.fill = fill;
    gWave.user = user;
    gWave.channels = 2;
    gWave.frames = format.samples > 0 ? format.samples : 1024;
    gWave.stop = 0;
    gWave.paused = 1;
    for (int i = 0; i < Wave::kBuffers; ++i) {
        gWave.data[i].assign(size_t(gWave.frames) * 2, 0);
        WAVEHDR &h = gWave.header[i];
        std::memset(&h, 0, sizeof h);
        h.lpData = reinterpret_cast<LPSTR>(gWave.data[i].data());
        h.dwBufferLength = DWORD(gWave.data[i].size() * sizeof(int16_t));
        waveOutPrepareHeader(gWave.device, &h, sizeof h);
        gWave.queued[i] = false;
    }
    DWORD id = 0;
    gWave.thread = CreateThread(nullptr, 0, waveThread, nullptr, 0, &id);
    if (!gWave.thread) {
        error = "CreateThread failed";
        closeAudio();
        return false;
    }
    SetThreadPriority(gWave.thread, THREAD_PRIORITY_ABOVE_NORMAL);
    format.freq = int(wf.nSamplesPerSec);
    format.channels = 2;
    format.samples = gWave.frames;
    return true;
}

void closeAudio() {
    if (gWave.thread) {
        gWave.stop = 1;
        SetEvent(gWave.event);
        WaitForSingleObject(gWave.thread, 2000);
        CloseHandle(gWave.thread);
        gWave.thread = nullptr;
    }
    if (gWave.device) {
        waveOutReset(gWave.device);
        for (int i = 0; i < Wave::kBuffers; ++i)
            if (gWave.header[i].dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(gWave.device, &gWave.header[i], sizeof(WAVEHDR));
        waveOutClose(gWave.device);
        gWave.device = nullptr;
    }
    if (gWave.event) {
        CloseHandle(gWave.event);
        gWave.event = nullptr;
    }
    if (gWave.lockReady) {
        DeleteCriticalSection(&gWave.lock);
        gWave.lockReady = false;
    }
}

void pauseAudio(bool paused) { gWave.paused = paused ? 1 : 0; }
void lockAudio() {
    if (gWave.lockReady) EnterCriticalSection(&gWave.lock);
}
void unlockAudio() {
    if (gWave.lockReady) LeaveCriticalSection(&gWave.lock);
}
const char *audioDriver() { return "waveout"; }

int padCount() {
    const UINT n = joyGetNumDevs();
    return int(n < 16 ? n : 16);
}

const char *padName(int index) {
    if (index < 0 || index >= 16 || !gPadInfo[index].known) return "Joystick";
    return gPadInfo[index].name[0] ? gPadInfo[index].name : "Joystick";
}

bool readPad(int index, RawPad &pad) {
    if (index < 0 || index >= 16) return false;
    PadInfo &info = gPadInfo[index];
    JOYINFOEX ji;
    std::memset(&ji, 0, sizeof ji);
    ji.dwSize = sizeof ji;
    ji.dwFlags = JOY_RETURNALL;
    if (joyGetPosEx(JOYSTICKID1 + UINT(index), &ji) != JOYERR_NOERROR) {
        info.known = false;
        return false;
    }
    if (!info.known) {
        std::memset(&info.caps, 0, sizeof info.caps);
        if (joyGetDevCapsA(JOYSTICKID1 + UINT(index), &info.caps, sizeof info.caps) != JOYERR_NOERROR) return false;
        std::strncpy(info.name, info.caps.szPname, sizeof info.name - 1);
        info.known = true;
    }
    const JOYCAPSA &c = info.caps;
    pad = RawPad{};
    pad.axisCount = int(c.wNumAxes);
    pad.buttonCount = int(c.wNumButtons);
    pad.buttons = ji.dwButtons;
    pad.axes[0] = axisValue(ji.dwXpos, c.wXmin, c.wXmax);
    pad.axes[1] = axisValue(ji.dwYpos, c.wYmin, c.wYmax);
    if (c.wCaps & JOYCAPS_HASZ) pad.axes[2] = axisValue(ji.dwZpos, c.wZmin, c.wZmax);
    if (c.wCaps & JOYCAPS_HASR) pad.axes[3] = axisValue(ji.dwRpos, c.wRmin, c.wRmax);
    if (c.wCaps & JOYCAPS_HASU) pad.axes[4] = axisValue(ji.dwUpos, c.wUmin, c.wUmax);
    if (c.wCaps & JOYCAPS_HASV) pad.axes[5] = axisValue(ji.dwVpos, c.wVmin, c.wVmax);
    if ((c.wCaps & JOYCAPS_HASPOV) && ji.dwPOV != JOY_POVCENTERED) pad.pov = int(ji.dwPOV);
    return true;
}

} // namespace ekron98
