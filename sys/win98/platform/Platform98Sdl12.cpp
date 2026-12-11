// The SDL 1.2 backend of Platform98.h (SDL.dll). SDL 1.2 makes the window,
// the OpenGL context, the waveOut/DirectSound output and the joysticks; the
// window is resized and made full screen through its HWND, because a new
// SDL_SetVideoMode would take a new OpenGL context on Windows and lose the
// textures.
//
// This file includes SDL 1.2's own SDL.h; it must not see sys/win98/sdl2.
#include "Platform98.h"

#include <cstring>
#include <string>
#include <vector>

// before SDL_syswm.h, which includes <windows.h> too
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <SDL/SDL.h>
#include <SDL/SDL_syswm.h>

#if SDL_MAJOR_VERSION != 1
#error "Platform98Sdl12.cpp needs SDL 1.2 headers"
#endif

namespace ekron98 {

namespace {

bool gWindowOpen = false;
HWND gHwnd = nullptr;
bool gRelative = false;
bool gMinimized = false;
int gMouseX = 0, gMouseY = 0;
bool gKeyDown[SDLK_LAST] = {};
std::vector<SDL_Joystick *> gJoysticks;
char gDriver[32] = {};

// SDL2 scancode values (sys/win98/sdl2/SDL.h)
enum {
    kScLeft = 80, kScRight = 79, kScUp = 82, kScDown = 81, kScHome = 74, kScEnd = 77, kScPageUp = 75,
    kScPageDown = 78, kScInsert = 73, kScDelete = 76, kScKpEnter = 88, kScKpDivide = 84, kScRCtrl = 228,
    kScRAlt = 230, kScPause = 72, kScNumLock = 83, kScPrintScreen = 70, kScLGui = 227, kScRGui = 231,
    kScApplication = 101
};

// SDL 1.2 on Windows reports the set-1 scan code without the extended bit;
// the keys that only differ by it come from the key symbol.
int scancodeOf(const SDL_keysym &k) {
    switch (k.sym) {
    case SDLK_LEFT: return kScLeft;
    case SDLK_RIGHT: return kScRight;
    case SDLK_UP: return kScUp;
    case SDLK_DOWN: return kScDown;
    case SDLK_HOME: return kScHome;
    case SDLK_END: return kScEnd;
    case SDLK_PAGEUP: return kScPageUp;
    case SDLK_PAGEDOWN: return kScPageDown;
    case SDLK_INSERT: return kScInsert;
    case SDLK_DELETE: return kScDelete;
    case SDLK_KP_ENTER: return kScKpEnter;
    case SDLK_KP_DIVIDE: return kScKpDivide;
    case SDLK_RCTRL: return kScRCtrl;
    case SDLK_RALT: return kScRAlt;
    case SDLK_PAUSE: return kScPause;
    case SDLK_NUMLOCK: return kScNumLock;
    case SDLK_PRINT: return kScPrintScreen;
    case SDLK_LSUPER: return kScLGui;
    case SDLK_RSUPER: return kScRGui;
    case SDLK_MENU: return kScApplication;
    default: return scancodeFromSet1(k.scancode, false);
    }
}

void appendUtf8(std::string &out, unsigned c) {
    if (c < 0x80) {
        out += char(c);
    } else if (c < 0x800) {
        out += char(0xC0 | (c >> 6));
        out += char(0x80 | (c & 0x3F));
    } else {
        out += char(0xE0 | (c >> 12));
        out += char(0x80 | ((c >> 6) & 0x3F));
        out += char(0x80 | (c & 0x3F));
    }
}

int sdlButton(Uint8 b) {
    switch (b) {
    case SDL_BUTTON_LEFT: return 1;
    case SDL_BUTTON_MIDDLE: return 2;
    case SDL_BUTTON_RIGHT: return 3;
    default: return 0;
    }
}

void grab(bool on) {
    SDL_WM_GrabInput(on ? SDL_GRAB_ON : SDL_GRAB_OFF);
    SDL_ShowCursor(on ? SDL_DISABLE : SDL_ENABLE);
}

// the queue of translated events: one SDL 1.2 key press can be two events
std::vector<Event> gPending;

void translate(const SDL_Event &in) {
    Event e;
    switch (in.type) {
    case SDL_QUIT:
        e.type = Event::Quit;
        gPending.push_back(e);
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        const bool down = in.type == SDL_KEYDOWN;
        const SDLKey sym = in.key.keysym.sym;
        e.type = down ? Event::KeyDown : Event::KeyUp;
        e.scancode = scancodeOf(in.key.keysym);
        if (sym > 0 && sym < SDLK_LAST) {
            e.repeat = down && gKeyDown[sym];
            gKeyDown[sym] = down;
        }
        // ASCII key symbols are SDL2 keycodes too (letters follow the layout)
        if (sym >= SDLK_a && sym <= SDLK_z) e.keycode = int(sym);
        if (e.scancode != 0) gPending.push_back(e);
        const unsigned u = in.key.keysym.unicode;
        if (down && u >= 32 && u != 127) {
            std::string text;
            appendUtf8(text, u);
            Event t;
            t.type = Event::Text;
            std::memcpy(t.text, text.c_str(), text.size() + 1);
            gPending.push_back(t);
        }
        break;
    }
    case SDL_MOUSEMOTION:
        e.type = Event::MouseMove;
        e.x = in.motion.x;
        e.y = in.motion.y;
        e.xrel = in.motion.xrel;
        e.yrel = in.motion.yrel;
        gMouseX = e.x;
        gMouseY = e.y;
        gPending.push_back(e);
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (in.button.button == SDL_BUTTON_WHEELUP || in.button.button == SDL_BUTTON_WHEELDOWN) {
            if (in.type == SDL_MOUSEBUTTONDOWN) {
                e.type = Event::Wheel;
                e.wheel = in.button.button == SDL_BUTTON_WHEELUP ? 1 : -1;
                gPending.push_back(e);
            }
            break;
        }
        e.button = sdlButton(in.button.button);
        if (e.button == 0) break;
        e.type = in.type == SDL_MOUSEBUTTONDOWN ? Event::MouseDown : Event::MouseUp;
        e.x = in.button.x;
        e.y = in.button.y;
        gPending.push_back(e);
        break;
    case SDL_ACTIVEEVENT:
        if (in.active.state & SDL_APPACTIVE) {
            const bool minimized = in.active.gain == 0;
            if (minimized != gMinimized) {
                e.type = minimized ? Event::Minimized : Event::Restored;
                gPending.push_back(e);
                gMinimized = minimized;
            }
        }
        if ((in.active.state & SDL_APPINPUTFOCUS) && in.active.gain == 0) {
            std::memset(gKeyDown, 0, sizeof gKeyDown);
            Event f;
            f.type = Event::FocusLost;
            gPending.push_back(f);
        }
        break;
    default:
        break;
    }
}

} // namespace

const char *backendName() { return "SDL 1.2"; }

bool init(std::string &error) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_NOPARACHUTE) != 0) {
        error = SDL_GetError();
        return false;
    }
    SDL_InitSubSystem(SDL_INIT_JOYSTICK); // optional
    return true;
}

void quit() {
    for (SDL_Joystick *j : gJoysticks)
        if (j) SDL_JoystickClose(j);
    gJoysticks.clear();
    gWindowOpen = false;
    gHwnd = nullptr;
    SDL_Quit();
}

bool openWindow(const char *titleUtf8, int w, int h, bool resizable, int depthBits, std::string &error) {
    if (gWindowOpen) {
        error = "only one window";
        return false;
    }
    // fit the screen: 1280x720 is more than many 98 desktops
    if (const SDL_VideoInfo *info = SDL_GetVideoInfo()) {
        while ((w > info->current_w - 32 || h > info->current_h - 64) && w > 320 && info->current_w > 0) {
            w = w * 4 / 5;
            h = h * 4 / 5;
        }
    }
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, depthBits > 0 ? depthBits : 16);
    SDL_WM_SetCaption(utf8ToAnsi(titleUtf8).c_str(), nullptr);
    Uint32 flags = SDL_OPENGL;
    if (resizable) flags |= SDL_RESIZABLE;
    if (!SDL_SetVideoMode(w, h, 0, flags)) {
        // 16-bit depth buffers are all some 98 cards have (Voodoo, Rage)
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
        if (!SDL_SetVideoMode(w, h, 0, flags)) {
            error = SDL_GetError();
            return false;
        }
    }
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    gHwnd = SDL_GetWMInfo(&wm) > 0 ? wm.window : nullptr;
    SDL_EnableUNICODE(1);
    SDL_EnableKeyRepeat(SDL_DEFAULT_REPEAT_DELAY, SDL_DEFAULT_REPEAT_INTERVAL);
    std::memset(gKeyDown, 0, sizeof gKeyDown);
    gMinimized = false;
    gWindowOpen = true;
    return true;
}

void closeWindow() {
    if (!gWindowOpen) return;
    if (gRelative) grab(false);
    gRelative = false;
    // SDL 1.2 has one window, closed with the video subsystem
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_InitSubSystem(SDL_INIT_VIDEO);
    gWindowOpen = false;
    gHwnd = nullptr;
    gPending.clear();
}

void setTitle(const char *titleUtf8) { SDL_WM_SetCaption(utf8ToAnsi(titleUtf8).c_str(), nullptr); }

void clientSize(int &w, int &h) {
    w = h = 0;
    RECT r = {};
    if (gHwnd && GetClientRect(gHwnd, &r)) {
        w = r.right - r.left;
        h = r.bottom - r.top;
    } else if (SDL_Surface *s = SDL_GetVideoSurface()) {
        w = s->w;
        h = s->h;
    }
}

bool setFullscreen(bool on) { return borderlessFullscreen(gHwnd, on); }

bool poll(Event &e) {
    if (gPending.empty()) {
        SDL_Event in;
        while (SDL_PollEvent(&in)) translate(in);
        if (gPending.empty()) return false;
    }
    e = gPending.front();
    gPending.erase(gPending.begin());
    return true;
}

void setRelativeMouse(bool on) {
    if (on == gRelative) return;
    gRelative = on;
    if (gWindowOpen) grab(on);
}

void *glProc(const char *name) { return SDL_GL_GetProcAddress(name); }
void swapBuffers() { SDL_GL_SwapBuffers(); }

bool setSwapInterval(int interval) {
    typedef BOOL(WINAPI * SwapIntervalFn)(int);
    auto fn = reinterpret_cast<SwapIntervalFn>(SDL_GL_GetProcAddress("wglSwapIntervalEXT"));
    return fn && fn(interval);
}

uint32_t ticks() { return SDL_GetTicks(); }
void delay(uint32_t ms) { SDL_Delay(ms); }

namespace {
AudioFill gFill = nullptr;
void *gFillUser = nullptr;
int gChannels = 2;
void SDLCALL audioCallback(void *, Uint8 *stream, int len) {
    gFill(gFillUser, reinterpret_cast<int16_t *>(stream), len / int(sizeof(int16_t) * gChannels));
}
bool gAudioOpen = false;
} // namespace

bool openAudio(AudioFormat &format, AudioFill fill, void *user, std::string &error) {
    closeAudio();
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        error = SDL_GetError();
        return false;
    }
    gFill = fill;
    gFillUser = user;
    SDL_AudioSpec want, have;
    std::memset(&want, 0, sizeof want);
    std::memset(&have, 0, sizeof have);
    want.freq = format.freq > 0 ? format.freq : 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = Uint16(format.samples > 0 ? format.samples : 1024);
    want.callback = audioCallback;
    if (SDL_OpenAudio(&want, &have) != 0) {
        want.freq = 44100; // what most 98 sound cards take
        if (SDL_OpenAudio(&want, &have) != 0) {
            error = SDL_GetError();
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return false;
        }
    }
    if (have.format != AUDIO_S16SYS || have.channels != 2) {
        error = "SDL 1.2 gave no 16-bit stereo output";
        SDL_CloseAudio();
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    gChannels = have.channels;
    format.freq = have.freq;
    format.channels = have.channels;
    format.samples = have.samples;
    gAudioOpen = true;
    return true;
}

void closeAudio() {
    if (!gAudioOpen) return;
    SDL_CloseAudio();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    gAudioOpen = false;
}

void pauseAudio(bool paused) {
    if (gAudioOpen) SDL_PauseAudio(paused ? 1 : 0);
}
void lockAudio() {
    if (gAudioOpen) SDL_LockAudio();
}
void unlockAudio() {
    if (gAudioOpen) SDL_UnlockAudio();
}
const char *audioDriver() {
    if (!SDL_AudioDriverName(gDriver, sizeof gDriver)) return "SDL 1.2";
    return gDriver;
}

int padCount() {
    if (!SDL_WasInit(SDL_INIT_JOYSTICK)) return 0;
    const int n = SDL_NumJoysticks();
    if (int(gJoysticks.size()) < n) gJoysticks.resize(size_t(n), nullptr);
    return n;
}

const char *padName(int index) {
    const char *name = index >= 0 ? SDL_JoystickName(index) : nullptr;
    return name ? name : "Joystick";
}

bool readPad(int index, RawPad &pad) {
    if (index < 0 || index >= int(gJoysticks.size())) return false;
    SDL_Joystick *&j = gJoysticks[size_t(index)];
    if (!j) j = SDL_JoystickOpen(index);
    if (!j) return false;
    SDL_JoystickUpdate();
    pad = RawPad{};
    pad.axisCount = SDL_JoystickNumAxes(j);
    for (int a = 0; a < pad.axisCount && a < 6; ++a) pad.axes[a] = SDL_JoystickGetAxis(j, a);
    pad.buttonCount = SDL_JoystickNumButtons(j);
    for (int b = 0; b < pad.buttonCount && b < 32; ++b)
        if (SDL_JoystickGetButton(j, b)) pad.buttons |= 1u << b;
    if (SDL_JoystickNumHats(j) > 0) {
        const Uint8 hat = SDL_JoystickGetHat(j, 0);
        static const int povOf[16] = {-1, 0, 9000, 4500, 18000, -1, 13500, -1, 27000, 31500, -1, -1, 22500, -1, -1, -1};
        pad.pov = povOf[hat & 15];
    }
    return true;
}

} // namespace ekron98
