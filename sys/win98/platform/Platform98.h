// The platform under sys/win98/sdl2/SDL.h (the SDL2 subset of the Windows
// 95/98/ME build): what a backend provides. Two backends implement it, one
// is linked (EKRON_WIN98_PLATFORM in CMake):
//
//   Platform98Win32.cpp  own Win32 layer: a window with a WGL (OpenGL 1.x)
//                        context, WM_* keyboard and mouse input, waveOut
//                        sound, winmm joysticks
//   Platform98Sdl12.cpp  SDL 1.2 (SDL.dll)
//
// Platform98Common.cpp has what both share on Windows (paths, clipboard),
// Platform98Input.cpp the key tables and the joystick-to-controller mapping;
// Sdl2Subset.cpp turns backend events into SDL2 events. Key values in events
// are SDL2's.
#ifndef EKRON98_PLATFORM98_H
#define EKRON98_PLATFORM98_H

#include <cstdint>
#include <string>

namespace ekron98 {

struct Event {
    enum Type {
        None,
        Quit,
        KeyDown,
        KeyUp,
        Text,
        MouseMove,
        MouseDown,
        MouseUp,
        Wheel,
        Minimized,
        Restored,
        FocusLost
    };
    Type type = None;
    int scancode = 0; // SDL_Scancode
    int keycode = 0;  // SDL_Keycode
    bool repeat = false;
    char text[16] = {}; // UTF-8
    int x = 0, y = 0, xrel = 0, yrel = 0;
    int button = 0; // SDL_BUTTON_*
    int wheel = 0;  // +1 away from the user
};

// ---- backend (Platform98Win32.cpp or Platform98Sdl12.cpp) ----
const char *backendName();
bool init(std::string &error);
void quit();
// A window with an OpenGL 1.x context (the only kind 9x drivers have).
bool openWindow(const char *titleUtf8, int w, int h, bool resizable, int depthBits, std::string &error);
void closeWindow();
void setTitle(const char *titleUtf8);
void clientSize(int &w, int &h);
bool setFullscreen(bool on); // borderless, over the whole screen
bool poll(Event &e);
void setRelativeMouse(bool on);
void *glProc(const char *name);
void swapBuffers();
bool setSwapInterval(int interval);
uint32_t ticks();
void delay(uint32_t ms);

// Sound: signed 16-bit interleaved. `fill` runs on the sound thread with the
// sound lock held.
typedef void (*AudioFill)(void *user, int16_t *out, int frames);
struct AudioFormat {
    int freq = 0, channels = 0, samples = 0;
};
bool openAudio(AudioFormat &format, AudioFill fill, void *user, std::string &error);
void closeAudio();
void pauseAudio(bool paused);
void lockAudio();
void unlockAudio();
const char *audioDriver();

// Joysticks, raw. Axes: X, Y, Z, R, U, V in -32768 .. 32767; pov in
// hundredths of a degree, -1 when centred.
struct RawPad {
    int axes[6] = {};
    int axisCount = 0;
    int buttonCount = 0;
    uint32_t buttons = 0; // bit 0 is button 1
    int pov = -1;
};
int padCount();
const char *padName(int index);
bool readPad(int index, RawPad &pad);

// ---- shared (Platform98Common.cpp, Platform98Input.cpp) ----
std::string basePath();                                     // with a trailing '\'
std::string prefPath(const char *org, const char *app);    // made, with a trailing '\'
bool setClipboardText(const char *utf8);
int displayRefreshRate();                                   // 0 when unknown
const char *userLanguage();                                 // "en", "es", "pt", "ru", ... or ""
std::string utf8ToAnsi(const char *utf8);
std::string ansiToUtf8(const char *ansi, int length = -1);
// PC scan code set 1 (what WM_KEYDOWN and SDL 1.2 on Windows report) to SDL_Scancode
int scancodeFromSet1(unsigned code, bool extended);
// The keycode a scancode has on a US keyboard (SDL2's default keymap)
int usKeycode(int scancode);

// Controller state from a raw joystick: X/Y left stick, Z/R right stick,
// the hat as the d-pad, buttons 1-4 A B X Y, 5-6 shoulders, then with 10 or
// more buttons 7-8 triggers, 9 back, 10 start, 11-12 stick clicks (the usual
// DirectInput pad), with fewer 7 back, 8 start.
struct PadState {
    bool buttons[15] = {};
    int axes[6] = {};
};
PadState mapPad(const RawPad &raw);

// Borderless full screen for a window of this process (both backends).
bool borderlessFullscreen(void *hwnd, bool on);

} // namespace ekron98

#endif // EKRON98_PLATFORM98_H
