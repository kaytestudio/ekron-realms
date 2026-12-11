// Key and joystick tables of the Windows 9x platform layer (Platform98.h):
// plain C++, so tests/realms/win98_sdl2_subset_test.cpp checks them on any
// system.
#include "Platform98.h"

#include <SDL.h> // sys/win98/sdl2: the SDL2 scancode, keycode and controller values

namespace ekron98 {

int scancodeFromSet1(unsigned code, bool extended) {
    if (extended) {
        switch (code) {
        case 0x1C: return SDL_SCANCODE_KP_ENTER;
        case 0x1D: return SDL_SCANCODE_RCTRL;
        case 0x35: return SDL_SCANCODE_KP_DIVIDE;
        case 0x37: return SDL_SCANCODE_PRINTSCREEN;
        case 0x38: return SDL_SCANCODE_RALT;
        case 0x45: return SDL_SCANCODE_NUMLOCKCLEAR;
        case 0x47: return SDL_SCANCODE_HOME;
        case 0x48: return SDL_SCANCODE_UP;
        case 0x49: return SDL_SCANCODE_PAGEUP;
        case 0x4B: return SDL_SCANCODE_LEFT;
        case 0x4D: return SDL_SCANCODE_RIGHT;
        case 0x4F: return SDL_SCANCODE_END;
        case 0x50: return SDL_SCANCODE_DOWN;
        case 0x51: return SDL_SCANCODE_PAGEDOWN;
        case 0x52: return SDL_SCANCODE_INSERT;
        case 0x53: return SDL_SCANCODE_DELETE;
        case 0x5B: return SDL_SCANCODE_LGUI;
        case 0x5C: return SDL_SCANCODE_RGUI;
        case 0x5D: return SDL_SCANCODE_APPLICATION;
        default: return SDL_SCANCODE_UNKNOWN;
        }
    }
    static const unsigned char table[0x59] = {
        0, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
        SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0, SDL_SCANCODE_MINUS,
        SDL_SCANCODE_EQUALS, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_TAB,
        // 0x10
        SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_T, SDL_SCANCODE_Y,
        SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_LEFTBRACKET,
        SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_RETURN, SDL_SCANCODE_LCTRL, SDL_SCANCODE_A, SDL_SCANCODE_S,
        // 0x20
        SDL_SCANCODE_D, SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_J, SDL_SCANCODE_K,
        SDL_SCANCODE_L, SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_APOSTROPHE, SDL_SCANCODE_GRAVE, SDL_SCANCODE_LSHIFT,
        SDL_SCANCODE_BACKSLASH, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_V,
        // 0x30
        SDL_SCANCODE_B, SDL_SCANCODE_N, SDL_SCANCODE_M, SDL_SCANCODE_COMMA, SDL_SCANCODE_PERIOD,
        SDL_SCANCODE_SLASH, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_KP_MULTIPLY, SDL_SCANCODE_LALT, SDL_SCANCODE_SPACE,
        SDL_SCANCODE_CAPSLOCK, SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4,
        SDL_SCANCODE_F5,
        // 0x40
        SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9, SDL_SCANCODE_F10,
        SDL_SCANCODE_PAUSE, SDL_SCANCODE_SCROLLLOCK, SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_9,
        SDL_SCANCODE_KP_MINUS, SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_5, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_PLUS,
        SDL_SCANCODE_KP_1,
        // 0x50
        SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_PERIOD, 0, 0,
        SDL_SCANCODE_NONUSBACKSLASH, SDL_SCANCODE_F11, SDL_SCANCODE_F12};
    return code < sizeof table ? int(table[code]) : int(SDL_SCANCODE_UNKNOWN);
}

int usKeycode(int sc) {
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return 'a' + (sc - SDL_SCANCODE_A);
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return '1' + (sc - SDL_SCANCODE_1);
    switch (sc) {
    case SDL_SCANCODE_UNKNOWN: return SDLK_UNKNOWN;
    case SDL_SCANCODE_0: return '0';
    case SDL_SCANCODE_RETURN: return SDLK_RETURN;
    case SDL_SCANCODE_ESCAPE: return SDLK_ESCAPE;
    case SDL_SCANCODE_BACKSPACE: return SDLK_BACKSPACE;
    case SDL_SCANCODE_TAB: return SDLK_TAB;
    case SDL_SCANCODE_SPACE: return SDLK_SPACE;
    case SDL_SCANCODE_MINUS: return '-';
    case SDL_SCANCODE_EQUALS: return '=';
    case SDL_SCANCODE_LEFTBRACKET: return '[';
    case SDL_SCANCODE_RIGHTBRACKET: return ']';
    case SDL_SCANCODE_BACKSLASH: return '\\';
    case SDL_SCANCODE_NONUSHASH: return '#';
    case SDL_SCANCODE_SEMICOLON: return ';';
    case SDL_SCANCODE_APOSTROPHE: return '\'';
    case SDL_SCANCODE_GRAVE: return '`';
    case SDL_SCANCODE_COMMA: return ',';
    case SDL_SCANCODE_PERIOD: return '.';
    case SDL_SCANCODE_SLASH: return '/';
    case SDL_SCANCODE_DELETE: return SDLK_DELETE;
    default: return SDL_SCANCODE_TO_KEYCODE(sc);
    }
}

PadState mapPad(const RawPad &raw) {
    PadState s;
    const auto button = [&](int number) { return number >= 1 && number <= 32 && (raw.buttons >> (number - 1)) & 1u; };
    s.buttons[SDL_CONTROLLER_BUTTON_A] = button(1);
    s.buttons[SDL_CONTROLLER_BUTTON_B] = button(2);
    s.buttons[SDL_CONTROLLER_BUTTON_X] = button(3);
    s.buttons[SDL_CONTROLLER_BUTTON_Y] = button(4);
    s.buttons[SDL_CONTROLLER_BUTTON_LEFTSHOULDER] = button(5);
    s.buttons[SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = button(6);
    if (raw.buttonCount >= 10) {
        s.axes[SDL_CONTROLLER_AXIS_TRIGGERLEFT] = button(7) ? 32767 : 0;
        s.axes[SDL_CONTROLLER_AXIS_TRIGGERRIGHT] = button(8) ? 32767 : 0;
        s.buttons[SDL_CONTROLLER_BUTTON_BACK] = button(9);
        s.buttons[SDL_CONTROLLER_BUTTON_START] = button(10);
        s.buttons[SDL_CONTROLLER_BUTTON_LEFTSTICK] = button(11);
        s.buttons[SDL_CONTROLLER_BUTTON_RIGHTSTICK] = button(12);
    } else {
        s.buttons[SDL_CONTROLLER_BUTTON_BACK] = button(7);
        s.buttons[SDL_CONTROLLER_BUTTON_START] = button(8);
    }
    if (raw.pov >= 0) {
        const int p = raw.pov % 36000;
        s.buttons[SDL_CONTROLLER_BUTTON_DPAD_UP] = p >= 31500 || p <= 4500;
        s.buttons[SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = p >= 4500 && p <= 13500;
        s.buttons[SDL_CONTROLLER_BUTTON_DPAD_DOWN] = p >= 13500 && p <= 22500;
        s.buttons[SDL_CONTROLLER_BUTTON_DPAD_LEFT] = p >= 22500 && p <= 31500;
    }
    if (raw.axisCount >= 2) {
        s.axes[SDL_CONTROLLER_AXIS_LEFTX] = raw.axes[0];
        s.axes[SDL_CONTROLLER_AXIS_LEFTY] = raw.axes[1];
    }
    if (raw.axisCount >= 4) {
        s.axes[SDL_CONTROLLER_AXIS_RIGHTX] = raw.axes[2];
        s.axes[SDL_CONTROLLER_AXIS_RIGHTY] = raw.axes[3];
    }
    return s;
}

} // namespace ekron98
