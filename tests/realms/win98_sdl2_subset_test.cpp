// The SDL2 subset of the Windows 9x build (sys/win98/sdl2/SDL.h,
// sys/win98/platform/Sdl2Subset.cpp) on a fake backend: events, keyboard
// state, controllers from joystick state, the float-to-16-bit sound path,
// and the key and pad tables (Platform98Input.cpp). Runs on any system.
#include <SDL.h>

#include "Platform98.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>

namespace {

int gChecks = 0, gFailures = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        ++gChecks;                                                                  \
        if (!(cond)) {                                                              \
            ++gFailures;                                                            \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        }                                                                           \
    } while (0)

// ---- the fake backend ----
std::deque<ekron98::Event> gIn;
bool gWindow = false, gRelative = false, gFullscreen = false;
int gW = 0, gH = 0;
uint32_t gTicks = 0;
ekron98::RawPad gPad;
bool gPadPresent = false;
ekron98::AudioFill gFill = nullptr;
void *gFillUser = nullptr;
int gLocks = 0;

} // namespace

namespace ekron98 {
const char *backendName() { return "fake"; }
bool init(std::string &) { return true; }
void quit() { gWindow = false; }
bool openWindow(const char *, int w, int h, bool, int, std::string &) {
    gWindow = true;
    gW = w;
    gH = h;
    return true;
}
void closeWindow() { gWindow = false; }
void setTitle(const char *) {}
void clientSize(int &w, int &h) {
    w = gW;
    h = gH;
}
bool setFullscreen(bool on) {
    gFullscreen = on;
    return true;
}
bool poll(Event &e) {
    if (gIn.empty()) return false;
    e = gIn.front();
    gIn.pop_front();
    return true;
}
void setRelativeMouse(bool on) { gRelative = on; }
void *glProc(const char *) { return nullptr; }
void swapBuffers() {}
bool setSwapInterval(int) { return true; }
uint32_t ticks() { return gTicks; }
void delay(uint32_t ms) { gTicks += ms; }
bool openAudio(AudioFormat &format, AudioFill fill, void *user, std::string &) {
    format.freq = 44100; // what the fake card takes
    format.channels = 2;
    gFill = fill;
    gFillUser = user;
    return true;
}
void closeAudio() { gFill = nullptr; }
void pauseAudio(bool) {}
void lockAudio() { ++gLocks; }
void unlockAudio() { --gLocks; }
const char *audioDriver() { return "fake"; }
int padCount() { return 2; }
const char *padName(int) { return "Fake pad"; }
bool readPad(int index, RawPad &pad) {
    if (index != 0 || !gPadPresent) return false;
    pad = gPad;
    return true;
}
std::string basePath() { return "C:\\GAME\\"; }
std::string prefPath(const char *, const char *) { return "C:\\WINDOWS\\Application Data\\K\\E\\"; }
bool setClipboardText(const char *) { return true; }
int displayRefreshRate() { return 75; }
const char *userLanguage() { return "es"; }
std::string utf8ToAnsi(const char *utf8) { return utf8 ? utf8 : ""; }
std::string ansiToUtf8(const char *ansi, int length) { return std::string(ansi, size_t(length < 0 ? 0 : length)); }
bool borderlessFullscreen(void *, bool) { return true; }
} // namespace ekron98

namespace {

ekron98::Event key(bool down, int scancode, bool repeat = false) {
    ekron98::Event e;
    e.type = down ? ekron98::Event::KeyDown : ekron98::Event::KeyUp;
    e.scancode = scancode;
    e.repeat = repeat;
    return e;
}

float gTone = 0.5f;
void SDLCALL renderTone(void *, Uint8 *stream, int len) {
    auto *out = reinterpret_cast<float *>(stream);
    for (int i = 0; i < len / int(sizeof(float)); ++i) out[i] = (i % 2) ? -gTone : gTone * 4.0f; // R clips
}

} // namespace

// The smallest step steady_clock makes, in seconds (sys/win98/compat/
// ekron98_chrono.cpp: the 9x libstdc++ alone steps by 1 ms or more).
double steadyClockStep() {
    using clock = std::chrono::steady_clock;
    double best = 1e9;
    for (int i = 0; i < 5; i++) {
        const auto t0 = clock::now();
        auto t1 = t0;
        const std::time_t limit = std::time(nullptr) + 3; // a clock that never moves
        while (t1 == t0 && std::time(nullptr) < limit) t1 = clock::now();
        best = std::min(best, std::chrono::duration<double>(t1 - t0).count());
    }
    return best;
}

int main() {
    const double step = steadyClockStep();
    std::printf("steady_clock step: %.6f ms\n", step * 1000.0);
#ifdef _WIN32
    {
        LARGE_INTEGER f{}, c{};
        const BOOL hf = QueryPerformanceFrequency(&f), hc = QueryPerformanceCounter(&c);
        std::printf("steady_clock: QueryPerformanceFrequency %d %lld, QueryPerformanceCounter %d %lld\n", int(hf),
                    (long long)f.QuadPart, int(hc), (long long)c.QuadPart);
    }
#endif
    CHECK(step > 0.0 && step < 0.0005); // QueryPerformanceCounter: 0.84 us on 9x hardware

    // tables
    CHECK(ekron98::scancodeFromSet1(0x11, false) == SDL_SCANCODE_W);
    CHECK(ekron98::scancodeFromSet1(0x1E, false) == SDL_SCANCODE_A);
    CHECK(ekron98::scancodeFromSet1(0x29, false) == SDL_SCANCODE_GRAVE);
    CHECK(ekron98::scancodeFromSet1(0x1C, false) == SDL_SCANCODE_RETURN);
    CHECK(ekron98::scancodeFromSet1(0x1C, true) == SDL_SCANCODE_KP_ENTER);
    CHECK(ekron98::scancodeFromSet1(0x48, false) == SDL_SCANCODE_KP_8);
    CHECK(ekron98::scancodeFromSet1(0x48, true) == SDL_SCANCODE_UP);
    CHECK(ekron98::scancodeFromSet1(0x1D, true) == SDL_SCANCODE_RCTRL);
    CHECK(ekron98::scancodeFromSet1(0x57, false) == SDL_SCANCODE_F11);
    CHECK(ekron98::scancodeFromSet1(0x58, false) == SDL_SCANCODE_F12);
    CHECK(ekron98::scancodeFromSet1(0x3B, false) == SDL_SCANCODE_F1);
    CHECK(ekron98::scancodeFromSet1(0x200, false) == SDL_SCANCODE_UNKNOWN);
    CHECK(ekron98::usKeycode(SDL_SCANCODE_W) == SDLK_w);
    CHECK(ekron98::usKeycode(SDL_SCANCODE_0) == SDLK_0);
    CHECK(ekron98::usKeycode(SDL_SCANCODE_GRAVE) == SDLK_BACKQUOTE);
    CHECK(ekron98::usKeycode(SDL_SCANCODE_ESCAPE) == SDLK_ESCAPE);
    CHECK(ekron98::usKeycode(SDL_SCANCODE_F6) == SDLK_F6);
    CHECK(ekron98::usKeycode(SDL_SCANCODE_KP_ENTER) == SDLK_KP_ENTER);
    CHECK(SDL_GetScancodeFromKey(SDLK_F9) == SDL_SCANCODE_F9);
    CHECK(SDL_GetScancodeFromKey(SDLK_e) == SDL_SCANCODE_E);
    for (int code = 1; code < 0x59; ++code) { // every scan code maps to a key whose keycode maps back
        const int sc = ekron98::scancodeFromSet1(unsigned(code), false);
        if (sc != SDL_SCANCODE_UNKNOWN) CHECK(SDL_GetScancodeFromKey(ekron98::usKeycode(sc)) == sc);
    }

    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER) == 0);

    // OpenGL 3 is refused, 1.x/2.x given
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *window = SDL_CreateWindow("t", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 480,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    CHECK(window != nullptr);
    CHECK(SDL_GL_CreateContext(window) == nullptr);
    CHECK(std::strlen(SDL_GetError()) > 0);
    SDL_DestroyWindow(window);
    CHECK(!gWindow);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
    window = SDL_CreateWindow("t", 0, 0, 800, 600, SDL_WINDOW_OPENGL);
    SDL_GLContext ctx = SDL_GL_CreateContext(window);
    CHECK(ctx != nullptr);
    CHECK(SDL_GL_GetCurrentWindow() == window);
    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(window, &w, &h);
    CHECK(w == 800 && h == 600);
    CHECK(SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP) == 0 && gFullscreen);
    CHECK(SDL_SetWindowFullscreen(window, 0) == 0 && !gFullscreen);
    SDL_DisplayMode mode{};
    CHECK(SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &mode) == 0 && mode.refresh_rate == 75);

    // keys: state, mods, repeat, text
    SDL_Event ev;
    gIn.push_back(key(true, SDL_SCANCODE_LCTRL));
    gIn.push_back(key(true, SDL_SCANCODE_L));
    gIn.push_back(key(true, SDL_SCANCODE_L, true));
    ekron98::Event text;
    text.type = ekron98::Event::Text;
    std::strcpy(text.text, "\xc3\xb1"); // ñ
    gIn.push_back(text);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_KEYDOWN && ev.key.keysym.scancode == SDL_SCANCODE_LCTRL);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_l && !ev.key.repeat &&
          (ev.key.keysym.mod & KMOD_CTRL));
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_KEYDOWN && ev.key.repeat);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_TEXTINPUT && std::strcmp(ev.text.text, "\xc3\xb1") == 0);
    CHECK(!SDL_PollEvent(&ev));
    CHECK(SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_L] == 1);
    SDL_StopTextInput();
    gIn.push_back(text);
    CHECK(!SDL_PollEvent(&ev)); // no text while text input is off
    SDL_StartTextInput();

    // focus loss lets go of held keys
    ekron98::Event focus;
    focus.type = ekron98::Event::FocusLost;
    gIn.push_back(focus);
    int ups = 0;
    bool focusEvent = false;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_KEYUP) ++ups;
        if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) focusEvent = true;
    }
    CHECK(ups == 2 && focusEvent);
    CHECK(SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_L] == 0);

    // mouse: relative motion, buttons, wheel
    CHECK(SDL_SetRelativeMouseMode(SDL_TRUE) == 0 && gRelative && SDL_GetRelativeMouseMode());
    ekron98::Event m;
    m.type = ekron98::Event::MouseMove;
    m.xrel = 5;
    m.yrel = -3;
    gIn.push_back(m);
    m = ekron98::Event{};
    m.type = ekron98::Event::MouseDown;
    m.button = SDL_BUTTON_LEFT;
    gIn.push_back(m);
    m = ekron98::Event{};
    m.type = ekron98::Event::Wheel;
    m.wheel = -1;
    gIn.push_back(m);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_MOUSEMOTION && ev.motion.xrel == 5 && ev.motion.yrel == -3);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT);
    CHECK((SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_MOUSEWHEEL && ev.wheel.y == -1);
    SDL_SetRelativeMouseMode(SDL_FALSE);

    // minimize/restore once each
    ekron98::Event mini;
    mini.type = ekron98::Event::Minimized;
    gIn.push_back(mini);
    gIn.push_back(mini);
    mini.type = ekron98::Event::Restored;
    gIn.push_back(mini);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_MINIMIZED);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_RESTORED);
    CHECK(!SDL_PollEvent(&ev));

    // pushed events come back in order
    SDL_Event pushed{};
    pushed.type = SDL_KEYDOWN;
    pushed.key.keysym.sym = SDLK_F1;
    CHECK(SDL_PushEvent(&pushed) == 1);
    CHECK(SDL_PollEvent(&ev) && ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_F1);

    // controllers: a 12-button pad with a hat
    gPadPresent = true;
    gPad = ekron98::RawPad{};
    gPad.axisCount = 4;
    gPad.buttonCount = 12;
    CHECK(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0);
    CHECK(SDL_NumJoysticks() == 2);
    CHECK(SDL_IsGameController(0) && !SDL_IsGameController(1));
    SDL_GameController *pad = SDL_GameControllerOpen(0);
    CHECK(pad != nullptr && std::strcmp(SDL_GameControllerName(pad), "Fake pad") == 0);
    gPad.buttons = 1u << 0 | 1u << 7 | 1u << 9; // A, right trigger, start
    gPad.pov = 9000;                            // right
    gPad.axes[0] = -32768;
    gPad.axes[3] = 16000;
    bool a = false, start = false, right = false, trigger = false, leftX = false;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_A) a = true;
        if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) start = true;
        if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) right = true;
        if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT &&
            ev.caxis.value == 32767)
            trigger = true;
        if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX && ev.caxis.value == -32768)
            leftX = true;
    }
    CHECK(a && start && right && trigger && leftX);
    CHECK(SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A) == 1);
    CHECK(SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B) == 0);
    CHECK(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) == 16000);
    // unplugged: removed after the next scan (every two seconds)
    gPadPresent = false;
    gTicks += 2500;
    bool removed = false;
    while (SDL_PollEvent(&ev))
        if (ev.type == SDL_CONTROLLERDEVICEREMOVED && ev.cdevice.which == 0) removed = true;
    CHECK(removed);
    SDL_GameControllerClose(pad);
    // an 8-button pad: 7 is back, 8 start
    ekron98::RawPad small;
    small.axisCount = 2;
    small.buttonCount = 8;
    small.buttons = 1u << 6;
    const ekron98::PadState ps = ekron98::mapPad(small);
    CHECK(ps.buttons[SDL_CONTROLLER_BUTTON_BACK] && !ps.buttons[SDL_CONTROLLER_BUTTON_START]);
    CHECK(ps.axes[SDL_CONTROLLER_AXIS_TRIGGERLEFT] == 0);
    small.pov = 31500; // up-left
    const ekron98::PadState diag = ekron98::mapPad(small);
    CHECK(diag.buttons[SDL_CONTROLLER_BUTTON_DPAD_UP] && diag.buttons[SDL_CONTROLLER_BUTTON_DPAD_LEFT] &&
          !diag.buttons[SDL_CONTROLLER_BUTTON_DPAD_RIGHT]);

    // sound: float stereo in, 16-bit out at the card's rate
    CHECK(SDL_InitSubSystem(SDL_INIT_AUDIO) == 0);
    SDL_AudioSpec want{}, have{};
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = renderTone;
    const SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    CHECK(dev != 0 && have.freq == 44100 && have.format == AUDIO_F32SYS && have.channels == 2);
    CHECK(gFill != nullptr);
    int16_t out[8] = {};
    if (gFill) gFill(gFillUser, out, 4);
    CHECK(out[0] == 32767);                                       // 2.0 clipped
    CHECK(std::abs(out[1] + int(0.5f * 32767.0f)) <= 1);          // -0.5
    SDL_LockAudioDevice(dev);
    CHECK(gLocks == 1);
    SDL_UnlockAudioDevice(dev);
    CHECK(gLocks == 0);
    CHECK(std::strcmp(SDL_GetCurrentAudioDriver(), "fake") == 0);
    SDL_CloseAudioDevice(dev);
    CHECK(gFill == nullptr);

    // paths and locale
    char *base = SDL_GetBasePath();
    CHECK(base && std::strcmp(base, "C:\\GAME\\") == 0);
    SDL_free(base);
    SDL_Locale *loc = SDL_GetPreferredLocales();
    CHECK(loc && loc[0].language && std::strcmp(loc[0].language, "es") == 0 && loc[1].language == nullptr);
    SDL_free(loc);

    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();

    std::printf("[win98-sdl2-subset] %d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
