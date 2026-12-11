// The SDL2 functions of sys/win98/sdl2/SDL.h on the Platform98.h backend.
// One window with one OpenGL 1.x context, one audio device (float stereo,
// converted to the backend's 16-bit), joysticks as game controllers.
#include <SDL.h>

#include "Platform98.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

struct SDL_Window {
    Uint32 id = 1;
    bool fullscreen = false;
};
struct SDL_GameController {
    int index = 0;
};

namespace {

std::string gError;
int setError(const std::string &text) {
    gError = text;
    return -1;
}

Uint32 gInit = 0;
std::deque<SDL_Event> gQueue;
Uint8 gKeys[SDL_NUM_SCANCODES] = {};
Uint32 gMouseButtons = 0;
int gMouseX = 0, gMouseY = 0;
bool gRelative = false;
bool gTextInput = true; // on by default on desktops, as in SDL2
bool gMinimized = false;

SDL_Window gWindow;
bool gWindowOpen = false;
bool gContext = false;
int gGlMajor = 2, gGlProfile = 0, gDepth = 24;
int gSwapInterval = 0;

// controllers: open state per joystick index, last mapped state
struct PadSlot {
    bool present = false;
    int open = 0; // SDL_GameControllerOpen count
    SDL_GameController handle;
    ekron98::PadState last;
};
std::vector<PadSlot> gPads;
Uint32 gPadScanAt = 0;

Uint16 currentMod() {
    Uint16 mod = 0;
    if (gKeys[SDL_SCANCODE_LSHIFT]) mod |= KMOD_LSHIFT;
    if (gKeys[SDL_SCANCODE_RSHIFT]) mod |= KMOD_RSHIFT;
    if (gKeys[SDL_SCANCODE_LCTRL]) mod |= KMOD_LCTRL;
    if (gKeys[SDL_SCANCODE_RCTRL]) mod |= KMOD_RCTRL;
    if (gKeys[SDL_SCANCODE_LALT]) mod |= KMOD_LALT;
    if (gKeys[SDL_SCANCODE_RALT]) mod |= KMOD_RALT;
    return mod;
}

void releaseAllKeys() {
    for (int sc = 0; sc < SDL_NUM_SCANCODES; ++sc) {
        if (!gKeys[sc]) continue;
        gKeys[sc] = 0;
        SDL_Event e{};
        e.type = SDL_KEYUP;
        e.key.windowID = gWindow.id;
        e.key.state = SDL_RELEASED;
        e.key.keysym.scancode = SDL_Scancode(sc);
        e.key.keysym.sym = ekron98::usKeycode(sc);
        gQueue.push_back(e);
    }
    gMouseButtons = 0;
}

void windowEvent(Uint8 id) {
    SDL_Event e{};
    e.type = SDL_WINDOWEVENT;
    e.window.windowID = gWindow.id;
    e.window.event = id;
    gQueue.push_back(e);
}

void translate(const ekron98::Event &in) {
    SDL_Event e{};
    switch (in.type) {
    case ekron98::Event::Quit:
        e.type = SDL_QUIT;
        gQueue.push_back(e);
        break;
    case ekron98::Event::KeyDown:
    case ekron98::Event::KeyUp: {
        const bool down = in.type == ekron98::Event::KeyDown;
        if (in.scancode > 0 && in.scancode < SDL_NUM_SCANCODES) gKeys[in.scancode] = down ? 1 : 0;
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.windowID = gWindow.id;
        e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        e.key.repeat = in.repeat ? 1 : 0;
        e.key.keysym.scancode = SDL_Scancode(in.scancode);
        e.key.keysym.sym = in.keycode ? in.keycode : ekron98::usKeycode(in.scancode);
        e.key.keysym.mod = currentMod();
        gQueue.push_back(e);
        break;
    }
    case ekron98::Event::Text:
        if (!gTextInput || in.text[0] == '\0') break;
        e.type = SDL_TEXTINPUT;
        e.text.windowID = gWindow.id;
        std::strncpy(e.text.text, in.text, sizeof(e.text.text) - 1);
        gQueue.push_back(e);
        break;
    case ekron98::Event::MouseMove:
        gMouseX = in.x;
        gMouseY = in.y;
        e.type = SDL_MOUSEMOTION;
        e.motion.windowID = gWindow.id;
        e.motion.state = gMouseButtons;
        e.motion.x = in.x;
        e.motion.y = in.y;
        e.motion.xrel = in.xrel;
        e.motion.yrel = in.yrel;
        gQueue.push_back(e);
        break;
    case ekron98::Event::MouseDown:
    case ekron98::Event::MouseUp: {
        const bool down = in.type == ekron98::Event::MouseDown;
        if (in.button >= 1 && in.button <= 5) {
            if (down) gMouseButtons |= SDL_BUTTON(in.button);
            else gMouseButtons &= ~SDL_BUTTON(in.button);
        }
        if (!gRelative) {
            gMouseX = in.x;
            gMouseY = in.y;
        }
        e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        e.button.windowID = gWindow.id;
        e.button.button = Uint8(in.button);
        e.button.state = down ? SDL_PRESSED : SDL_RELEASED;
        e.button.clicks = 1;
        e.button.x = gMouseX;
        e.button.y = gMouseY;
        gQueue.push_back(e);
        break;
    }
    case ekron98::Event::Wheel:
        e.type = SDL_MOUSEWHEEL;
        e.wheel.windowID = gWindow.id;
        e.wheel.y = in.wheel;
        gQueue.push_back(e);
        break;
    case ekron98::Event::Minimized:
        if (!gMinimized) windowEvent(SDL_WINDOWEVENT_MINIMIZED);
        gMinimized = true;
        break;
    case ekron98::Event::Restored:
        if (gMinimized) windowEvent(SDL_WINDOWEVENT_RESTORED);
        gMinimized = false;
        break;
    case ekron98::Event::FocusLost:
        releaseAllKeys();
        windowEvent(SDL_WINDOWEVENT_FOCUS_LOST);
        break;
    case ekron98::Event::None:
        break;
    }
}

// Joysticks: added/removed every two seconds, buttons and axes every poll.
void updatePads() {
    if (!(gInit & SDL_INIT_GAMECONTROLLER)) return;
    const Uint32 time = ekron98::ticks();
    const bool rescan = time - gPadScanAt >= 2000;
    if (rescan) gPadScanAt = time;
    const int count = ekron98::padCount();
    if (int(gPads.size()) < count) gPads.resize(size_t(count));
    for (int i = 0; i < int(gPads.size()); ++i) {
        PadSlot &slot = gPads[size_t(i)];
        if (!slot.present && !rescan) continue;
        ekron98::RawPad raw;
        const bool ok = i < count && ekron98::readPad(i, raw);
        SDL_Event e{};
        if (ok != slot.present) {
            slot.present = ok;
            e.type = ok ? SDL_CONTROLLERDEVICEADDED : SDL_CONTROLLERDEVICEREMOVED;
            e.cdevice.which = i; // device index == instance id here
            gQueue.push_back(e);
            if (!ok) {
                slot.last = ekron98::PadState{};
                continue;
            }
        }
        if (!ok || slot.open == 0) continue;
        const ekron98::PadState now = ekron98::mapPad(raw);
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b) {
            if (now.buttons[b] == slot.last.buttons[b]) continue;
            SDL_Event be{};
            be.type = now.buttons[b] ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
            be.cbutton.which = i;
            be.cbutton.button = Uint8(b);
            be.cbutton.state = now.buttons[b] ? SDL_PRESSED : SDL_RELEASED;
            gQueue.push_back(be);
        }
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX; ++a) {
            if (now.axes[a] == slot.last.axes[a]) continue;
            SDL_Event ae{};
            ae.type = SDL_CONTROLLERAXISMOTION;
            ae.caxis.which = i;
            ae.caxis.axis = Uint8(a);
            ae.caxis.value = Sint16(std::clamp(now.axes[a], -32768, 32767));
            gQueue.push_back(ae);
        }
        slot.last = now;
    }
}

char *duplicate(const std::string &text) {
    char *out = static_cast<char *>(std::malloc(text.size() + 1));
    if (out) std::memcpy(out, text.c_str(), text.size() + 1);
    return out;
}

// audio: the SDL2 callback renders float stereo, the backend wants 16-bit
struct AudioDevice {
    SDL_AudioCallback callback = nullptr;
    void *user = nullptr;
    int channels = 2;
    std::vector<float> scratch;
};
AudioDevice gAudio;
bool gAudioOpen = false;

void audioFill(void *, int16_t *out, int frames) {
    const size_t samples = size_t(frames) * size_t(gAudio.channels);
    if (gAudio.scratch.size() < samples) gAudio.scratch.resize(samples);
    float *buf = gAudio.scratch.data();
    std::memset(buf, 0, samples * sizeof(float));
    gAudio.callback(gAudio.user, reinterpret_cast<Uint8 *>(buf), int(samples * sizeof(float)));
    for (size_t i = 0; i < samples; ++i) {
        const float v = std::clamp(buf[i], -1.0f, 1.0f);
        out[i] = int16_t(v * 32767.0f);
    }
}

} // namespace

// ------------------------------------------------------------------ core --
int SDL_Init(Uint32 flags) {
    if (gInit == 0) {
        std::string err;
        if (!ekron98::init(err)) return setError(err);
        gInit |= SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER;
    }
    return SDL_InitSubSystem(flags);
}

int SDL_InitSubSystem(Uint32 flags) {
    if (gInit == 0 && flags) return SDL_Init(flags);
    if (flags & (SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK)) {
        gInit |= SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK;
        gPadScanAt = ekron98::ticks();
        const int count = ekron98::padCount();
        gPads.assign(size_t(count), PadSlot{});
        for (int i = 0; i < count; ++i) {
            ekron98::RawPad raw;
            gPads[size_t(i)].present = ekron98::readPad(i, raw);
        }
    }
    if (flags & SDL_INIT_AUDIO) gInit |= SDL_INIT_AUDIO;
    return 0;
}

void SDL_QuitSubSystem(Uint32 flags) {
    if (flags & SDL_INIT_AUDIO) {
        if (gAudioOpen) SDL_CloseAudioDevice(1);
        gInit &= ~Uint32(SDL_INIT_AUDIO);
    }
    if (flags & (SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK)) {
        gPads.clear();
        gInit &= ~Uint32(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
    }
}

void SDL_Quit(void) {
    if (gInit == 0) return;
    SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER);
    if (gWindowOpen) SDL_DestroyWindow(&gWindow);
    ekron98::quit();
    gInit = 0;
    gQueue.clear();
}

void SDL_SetMainReady(void) {}
const char *SDL_GetError(void) { return gError.c_str(); }
void SDL_free(void *mem) { std::free(mem); }
char *SDL_GetBasePath(void) {
    const std::string base = ekron98::basePath();
    return base.empty() ? nullptr : duplicate(base);
}
char *SDL_GetPrefPath(const char *org, const char *app) {
    const std::string pref = ekron98::prefPath(org, app);
    if (pref.empty()) {
        setError("could not make the settings folder");
        return nullptr;
    }
    return duplicate(pref);
}
SDL_Locale *SDL_GetPreferredLocales(void) {
    const char *lang = ekron98::userLanguage();
    if (!lang || !*lang) return nullptr;
    // one locale and the terminating entry, strings after them, one block
    const size_t len = std::strlen(lang) + 1;
    auto *block = static_cast<char *>(std::malloc(2 * sizeof(SDL_Locale) + len));
    if (!block) return nullptr;
    auto *locales = reinterpret_cast<SDL_Locale *>(block);
    char *text = block + 2 * sizeof(SDL_Locale);
    std::memcpy(text, lang, len);
    locales[0] = SDL_Locale{text, nullptr};
    locales[1] = SDL_Locale{nullptr, nullptr};
    return locales;
}
int SDL_SetClipboardText(const char *text) {
    return ekron98::setClipboardText(text ? text : "") ? 0 : setError("clipboard unavailable");
}
Uint32 SDL_GetTicks(void) { return ekron98::ticks(); }
void SDL_Delay(Uint32 ms) { ekron98::delay(ms); }

// ----------------------------------------------------------------- video --
SDL_Window *SDL_CreateWindow(const char *title, int, int, int w, int h, Uint32 flags) {
    if (gWindowOpen) {
        setError("only one window");
        return nullptr;
    }
    std::string err;
    if (!ekron98::openWindow(title ? title : "", w, h, (flags & SDL_WINDOW_RESIZABLE) != 0, gDepth, err)) {
        setError(err);
        return nullptr;
    }
    gWindowOpen = true;
    gWindow = SDL_Window{};
    gMinimized = false;
    if (gSwapInterval) ekron98::setSwapInterval(gSwapInterval);
    if (flags & SDL_WINDOW_FULLSCREEN) SDL_SetWindowFullscreen(&gWindow, flags & SDL_WINDOW_FULLSCREEN_DESKTOP);
    return &gWindow;
}

void SDL_DestroyWindow(SDL_Window *window) {
    if (window != &gWindow || !gWindowOpen) return;
    if (gRelative) SDL_SetRelativeMouseMode(SDL_FALSE);
    ekron98::closeWindow();
    gWindowOpen = false;
    gContext = false;
}

Uint32 SDL_GetWindowID(SDL_Window *window) { return window ? window->id : 0; }
void SDL_SetWindowTitle(SDL_Window *window, const char *title) {
    if (window == &gWindow && gWindowOpen) ekron98::setTitle(title ? title : "");
}
void SDL_GetWindowSize(SDL_Window *window, int *w, int *h) {
    int cw = 0, ch = 0;
    if (window == &gWindow && gWindowOpen) ekron98::clientSize(cw, ch);
    if (w) *w = cw;
    if (h) *h = ch;
}
int SDL_SetWindowFullscreen(SDL_Window *window, Uint32 flags) {
    if (window != &gWindow || !gWindowOpen) return setError("no window");
    const bool on = (flags & SDL_WINDOW_FULLSCREEN) != 0;
    if (on == window->fullscreen) return 0;
    if (!ekron98::setFullscreen(on)) return setError("full screen failed");
    window->fullscreen = on;
    return 0;
}
int SDL_GetWindowDisplayIndex(SDL_Window *) { return 0; }
int SDL_GetCurrentDisplayMode(int displayIndex, SDL_DisplayMode *mode) {
    if (displayIndex != 0 || !mode) return setError("no such display");
    *mode = SDL_DisplayMode{};
    mode->refresh_rate = ekron98::displayRefreshRate();
    return 0;
}

int SDL_GL_SetAttribute(SDL_GLattr attr, int value) {
    switch (attr) {
    case SDL_GL_CONTEXT_MAJOR_VERSION: gGlMajor = value; break;
    case SDL_GL_CONTEXT_PROFILE_MASK: gGlProfile = value; break;
    case SDL_GL_DEPTH_SIZE: gDepth = value; break;
    default: break;
    }
    return 0;
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window *window) {
    if (window != &gWindow || !gWindowOpen) {
        setError("no window");
        return nullptr;
    }
    // The window has its context already (WGL or SDL 1.2's SetVideoMode).
    // Windows 9x drivers stop at OpenGL 1.x/2.x without the 3.x context API.
    if (gGlMajor >= 3 || gGlProfile != 0) {
        setError("OpenGL 3 contexts are not available on Windows 9x");
        return nullptr;
    }
    gContext = true;
    return &gContext;
}
int SDL_GL_MakeCurrent(SDL_Window *, SDL_GLContext context) { return context == &gContext ? 0 : setError("no context"); }
void SDL_GL_DeleteContext(SDL_GLContext context) {
    if (context == &gContext) gContext = false;
}
SDL_Window *SDL_GL_GetCurrentWindow(void) { return gContext && gWindowOpen ? &gWindow : nullptr; }
void SDL_GL_GetDrawableSize(SDL_Window *window, int *w, int *h) { SDL_GetWindowSize(window, w, h); }
void *SDL_GL_GetProcAddress(const char *proc) { return gWindowOpen ? ekron98::glProc(proc) : nullptr; }
int SDL_GL_SetSwapInterval(int interval) {
    if (interval < 0) interval = 1; // adaptive: plain vsync
    gSwapInterval = interval;
    if (!gWindowOpen) return 0;
    return ekron98::setSwapInterval(interval) ? 0 : setError("no WGL_EXT_swap_control");
}
int SDL_GL_GetSwapInterval(void) { return gSwapInterval; }
void SDL_GL_SwapWindow(SDL_Window *window) {
    if (window == &gWindow && gWindowOpen) ekron98::swapBuffers();
}

// ---------------------------------------------------------------- events --
int SDL_PollEvent(SDL_Event *event) {
    if (gQueue.empty()) {
        ekron98::Event in;
        while (ekron98::poll(in)) translate(in);
        updatePads();
    }
    if (gQueue.empty()) return 0;
    if (event) *event = gQueue.front();
    gQueue.pop_front();
    return 1;
}

int SDL_PushEvent(SDL_Event *event) {
    if (!event) return -1;
    gQueue.push_back(*event);
    return 1;
}

const Uint8 *SDL_GetKeyboardState(int *numkeys) {
    if (numkeys) *numkeys = SDL_NUM_SCANCODES;
    return gKeys;
}

SDL_Scancode SDL_GetScancodeFromKey(SDL_Keycode key) {
    for (int sc = 1; sc < SDL_NUM_SCANCODES; ++sc)
        if (ekron98::usKeycode(sc) == key) return SDL_Scancode(sc);
    return SDL_SCANCODE_UNKNOWN;
}

Uint32 SDL_GetMouseState(int *x, int *y) {
    if (x) *x = gMouseX;
    if (y) *y = gMouseY;
    return gMouseButtons;
}

int SDL_SetRelativeMouseMode(SDL_bool enabled) {
    gRelative = enabled == SDL_TRUE;
    if (gWindowOpen) ekron98::setRelativeMouse(gRelative);
    return 0;
}
SDL_bool SDL_GetRelativeMouseMode(void) { return gRelative ? SDL_TRUE : SDL_FALSE; }
void SDL_StartTextInput(void) { gTextInput = true; }
void SDL_StopTextInput(void) { gTextInput = false; }

// ----------------------------------------------------------- controllers --
int SDL_NumJoysticks(void) { return (gInit & SDL_INIT_GAMECONTROLLER) ? int(gPads.size()) : 0; }
SDL_bool SDL_IsGameController(int index) {
    if (index < 0 || index >= int(gPads.size()) || !gPads[size_t(index)].present) return SDL_FALSE;
    ekron98::RawPad raw;
    return ekron98::readPad(index, raw) && raw.axisCount >= 2 ? SDL_TRUE : SDL_FALSE;
}
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int index) { return index; }
SDL_GameController *SDL_GameControllerOpen(int index) {
    if (!SDL_IsGameController(index)) {
        setError("not a game controller");
        return nullptr;
    }
    PadSlot &slot = gPads[size_t(index)];
    ++slot.open;
    slot.handle.index = index;
    ekron98::RawPad raw;
    if (ekron98::readPad(index, raw)) slot.last = ekron98::mapPad(raw);
    return &slot.handle;
}
void SDL_GameControllerClose(SDL_GameController *controller) {
    if (!controller || controller->index >= int(gPads.size())) return;
    PadSlot &slot = gPads[size_t(controller->index)];
    if (slot.open > 0) --slot.open;
}
const char *SDL_GameControllerName(SDL_GameController *controller) {
    return controller ? ekron98::padName(controller->index) : nullptr;
}
Uint8 SDL_GameControllerGetButton(SDL_GameController *controller, SDL_GameControllerButton button) {
    if (!controller || controller->index >= int(gPads.size()) || button < 0 || button >= SDL_CONTROLLER_BUTTON_MAX)
        return 0;
    return gPads[size_t(controller->index)].last.buttons[button] ? 1 : 0;
}
Sint16 SDL_GameControllerGetAxis(SDL_GameController *controller, SDL_GameControllerAxis axis) {
    if (!controller || controller->index >= int(gPads.size()) || axis < 0 || axis >= SDL_CONTROLLER_AXIS_MAX)
        return 0;
    return Sint16(std::clamp(gPads[size_t(controller->index)].last.axes[axis], -32768, 32767));
}

// ----------------------------------------------------------------- audio --
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *, int iscapture, const SDL_AudioSpec *desired,
                                      SDL_AudioSpec *obtained, int) {
    if (iscapture || !desired || !desired->callback) {
        setError("unsupported audio request");
        return 0;
    }
    if (gAudioOpen) {
        setError("audio device already open");
        return 0;
    }
    gAudio = AudioDevice{};
    gAudio.callback = desired->callback;
    gAudio.user = desired->userdata;
    ekron98::AudioFormat format;
    format.freq = desired->freq > 0 ? desired->freq : 44100;
    format.channels = 2;
    format.samples = desired->samples ? desired->samples : 1024;
    std::string err;
    if (!ekron98::openAudio(format, audioFill, nullptr, err)) {
        setError(err);
        return 0;
    }
    gAudio.channels = format.channels;
    gAudioOpen = true;
    if (obtained) {
        *obtained = *desired;
        obtained->freq = format.freq;
        obtained->format = AUDIO_F32SYS; // converted to 16-bit in audioFill
        obtained->channels = Uint8(format.channels);
        obtained->samples = Uint16(format.samples);
        obtained->size = Uint32(format.samples * format.channels * int(sizeof(float)));
    }
    return 1;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID dev) {
    if (dev != 1 || !gAudioOpen) return;
    ekron98::closeAudio();
    gAudioOpen = false;
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pauseOn) {
    if (dev == 1 && gAudioOpen) ekron98::pauseAudio(pauseOn != 0);
}
void SDL_LockAudioDevice(SDL_AudioDeviceID dev) {
    if (dev == 1 && gAudioOpen) ekron98::lockAudio();
}
void SDL_UnlockAudioDevice(SDL_AudioDeviceID dev) {
    if (dev == 1 && gAudioOpen) ekron98::unlockAudio();
}
const char *SDL_GetCurrentAudioDriver(void) { return gAudioOpen ? ekron98::audioDriver() : nullptr; }
