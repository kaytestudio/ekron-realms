# Windows 98 and ME: what a port would need

The 32-bit Windows build (`ekron-realms-<version>-windows-x86.zip`, see [BUILD.md](../BUILD.md#windows-xp-and-vista-32-bit)) starts at Windows XP SP3. Windows 98 and ME are a different system (Windows 9x, not NT), and nearly every layer of the game would have to change for them. This is the list of what blocks it and what could replace it. Only the renderer is done.

## What blocks it

| Layer | Now | On Windows 98 |
| :--- | :--- | :--- |
| Window, input, sound | SDL2 | SDL2 needs Windows XP: it uses the Unicode (`W`) functions and raw input (`_WIN32_WINNT 0x501` in `src/core/windows/SDL_windows.h`). SDL 1.2 still ran on Windows 95/98. |
| Graphics | OpenGL 3.3 Core, or the OpenGL 1.x renderer | The last GeForce and Radeon drivers for Windows 98 stop at OpenGL 2.0, and most cards of that time at 1.x. Done: `sys/desktop/DesktopRendererGL1.cpp` draws with OpenGL 1.1 (fixed-function lighting, client arrays, display lists, power-of-two textures) when OpenGL 3.3 can't be started, or with `vid_renderer gl1`. |
| C++ runtime | MinGW-w64 GCC, C++17, `std::thread`, `std::filesystem` | MinGW-w64 and its winpthreads target XP and later. `std::filesystem` uses the `W` file functions, which Windows 98 only has through the Microsoft Layer for Unicode (`unicows.dll`). A Windows 98 build needs an older toolchain (MinGW.org GCC, which still targets `msvcrt.dll` on 9x) and C++ code without `std::filesystem` and `std::thread`, or small replacements for both. |
| Networking | `getaddrinfo` (`realms/src/Net.cpp`) | `getaddrinfo` is Windows XP's; Windows 98 has `gethostbyname` (Winsock 2 is there, as an update on Windows 95). |
| Free Pascal core and game | Free Pascal 3.2.2, i386-win32 | The i386-win32 target is the same one, but Free Pascal 3.x programs are not tested on Windows 9x any more; whether the RTL's `SysUtils` and the DLL start-up work there has to be tried. |
| Intro video | Media Foundation (Windows 7) | Already skipped on XP and Vista; on 98 too. |
| Import check | `tools/check_pe_imports.py --windows xp` | Its export lists are ReactOS's (Windows Server 2003). Windows 98 would need its own lists of what `kernel32.dll`, `user32.dll`, `gdi32.dll`, `msvcrt.dll`, `ws2_32.dll` and `opengl32.dll` export. |

The game's data is also large for a machine of that time: the city models and textures in `sys/android/app/src/main/assets` load into memory together, and a Windows 98 PC typically has 64 to 256 MB.

## A possible order

1. **Renderer (done):** the OpenGL 1.x renderer behind the same interface as the OpenGL 3.3 one, chosen when the driver has no 3.3. It also runs old XP machines (GeForce FX, Intel GMA). CI draws a frame with it on Mesa's llvmpipe; it hasn't been tried on a real Windows 98 driver.
2. **Platform layer:** a Win32 window, input (`WM_*` messages, DirectInput or `joyGetPosEx`) and sound (`waveOut` or DirectSound) layer next to the SDL2 one, or SDL 1.2.
3. **Toolchain:** a container with MinGW.org GCC (or another compiler that still targets Windows 9x), with `std::filesystem`, `std::thread` and `getaddrinfo` replaced where it builds.
4. **Checks:** Windows 98 export lists for `check_pe_imports.py`. Wine can be set to report Windows 98 (`winecfg`), but it still has the NT functions, so only the import check or a real Windows 98 (or a virtual machine) shows what is missing.
5. **Data:** smaller textures and fewer props for low-memory machines.
