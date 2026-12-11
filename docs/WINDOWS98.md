# Windows 98 and ME: what a port would need

The 32-bit Windows build (`ekron-realms-<version>-windows-x86.zip`, see [BUILD.md](../BUILD.md#windows-xp-and-vista-32-bit)) starts at Windows XP SP3. Windows 98 and ME are a different system (Windows 9x, not NT), and nearly every layer of the game would have to change for them. This is the list of what blocks it and what could replace it. The renderer, the toolchain and the import check are done; the game itself doesn't build for 98 yet.

## What blocks it

| Layer | Now | On Windows 98 |
| :--- | :--- | :--- |
| Window, input, sound | SDL2 | SDL2 needs Windows XP: it uses the Unicode (`W`) functions and raw input (`_WIN32_WINNT 0x501` in `src/core/windows/SDL_windows.h`). SDL 1.2 still ran on Windows 95/98. |
| Graphics | OpenGL 3.3 Core, or the OpenGL 1.x renderer | The last GeForce and Radeon drivers for Windows 98 stop at OpenGL 2.0, and most cards of that time at 1.x. Done: `sys/desktop/DesktopRendererGL1.cpp` draws with OpenGL 1.1 (fixed-function lighting, client arrays, display lists, power-of-two textures) when OpenGL 3.3 can't be started, or with `vid_renderer gl1`. |
| C++ runtime | MinGW-w64 GCC, C++17, `std::thread`, `std::filesystem` | MinGW-w64 and its winpthreads target XP and later. `std::filesystem` uses the `W` file functions, which Windows 98 only has through the Microsoft Layer for Unicode (`unicows.dll`). A Windows 98 build needs an older toolchain (MinGW.org GCC, which still targets `msvcrt.dll` on 9x) and C++ code without `std::filesystem` and `std::thread`, or small replacements for both. |
| Networking | `getaddrinfo` (`realms/src/Net.cpp`) | `getaddrinfo` is Windows XP's; Windows 98 has `gethostbyname` (Winsock 2 is there, as an update on Windows 95). |
| Free Pascal core and game | Free Pascal 3.2.2, i386-win32 | The i386-win32 target is the same one, but Free Pascal 3.x programs are not tested on Windows 9x any more; whether the RTL's `SysUtils` and the DLL start-up work there has to be tried. |
| Intro video | Media Foundation (Windows 7) | Already skipped on XP and Vista; on 98 too. |
| Import check | `tools/check_pe_imports.py --windows xp` | Done: `--windows 98` takes the XP lists, removes every function that [KernelEx](https://github.com/metaxor/KernelEx) (the compatibility layer for 98 SE and ME) had to add or stub, accepts only DLLs that come with 98 SE and PE headers up to 4.10. It is stricter than a real 98, never looser, as far as KernelEx's lists go. |

## What the XP package imports that 98 lacks

The XP job in CI lists it (`check_pe_imports.py --windows 98` on the package, as notices). At the time of writing:

- `realms_core.dll` and `realms_game.dll` (Free Pascal 3.2.2 RTL): `OpenThread` and `TryEnterCriticalSection` are not in Windows 98 at all, so the DLLs don't load. The RTL has a `SUPPORT_WIN95` define for the second (it looks it up at run time); `OpenThread` (for thread names) needs the same. The rest are W functions that 98 only has as stubs (`CreateFileW`, `LoadLibraryW`, `FormatMessageW`, `CompareStringW`, `GetLocaleInfoW`, `CharUpperBuffW`, `CharLowerBuffW`): they load but fail, and the RTL opens every file with `CreateFileW`. So the 98 build needs an RTL built with `SUPPORT_WIN95` and patched to fall back to the A functions, or the Microsoft Layer for Unicode (`unicows.dll`) linked in front of it.
- `ekron-realms.exe`: `std::filesystem` (the W file functions, volume functions and `CreateHardLinkW`), `getaddrinfo`/`freeaddrinfo`, `AttachConsole` (`WindowsConsole.cpp`), `GetFileSizeEx`, `GetThreadTimes` and `TryEnterCriticalSection` from winpthreads, and a PE header asking for 5.1.
- `SDL2.dll`: about 40 functions, raw input, `setupapi.dll`; it is replaced by SDL 1.2 or the own Win32 layer anyway.

The game's data is also large for a machine of that time: the city models and textures in `sys/android/app/src/main/assets` load into memory together, and a Windows 98 PC typically has 64 to 256 MB.

## A possible order

1. **Renderer (done):** the OpenGL 1.x renderer behind the same interface as the OpenGL 3.3 one, chosen when the driver has no 3.3. It also runs old XP machines (GeForce FX, Intel GMA). CI draws a frame with it on Mesa's llvmpipe; it hasn't been tried on a real Windows 98 driver.
2. **Platform layer:** a Win32 window, input (`WM_*` messages, DirectInput or `joyGetPosEx`) and sound (`waveOut` or DirectSound) layer next to the SDL2 one, or SDL 1.2.
3. **Toolchain (done):** `tools/docker/windows-98.Dockerfile` builds GCC 9.5 for `i686-pc-mingw32` with the MinGW.org runtime (WSL 5.4.2: `msvcrt.dll` and the ANSI API, libgcc and libstdc++ linked in, win32 threads, i686 and later), SDL 1.2 and the Free Pascal cross compiler, with Wine set to Windows 98. `cmake/toolchains/i686-pc-mingw32.cmake` is the CMake side. libstdc++ is built without `std::filesystem` (it needs MinGW-w64 and would call the W file functions) and its win32 threads have no `std::thread` or `std::mutex`; libgcc's mutexes use `CreateSemaphoreA` instead of the W stub. Left in the code, from the first report: `std::mutex`/`std::thread`/`std::this_thread` (`GameServer`, `Screenshot`, the sound mixer and some tests), `std::filesystem`, `getaddrinfo` (`Net.cpp`) and `_putenv_s` (two tests); everything else in the core and the tests compiles.
4. **Checks (done):** `check_pe_imports.py --windows 98`. Wine can be set to report Windows 98, but it still has the NT functions, so only the import check or a real Windows 98 (or a virtual machine) shows what is missing.

`docker compose run --rm windows-98` (`tools/build_windows_98.sh`) builds `tools/win98/probe.cpp`, checks it and `SDL.dll` for Windows 98, runs it under Wine and puts `ekron-realms-<version>-windows98-probe.zip` in `output/`: the probe and SDL.dll, for a first try on a real Windows 98 (`probe98 > probe98.txt`, every line should say ok). It also writes `output/windows98-report.txt`: the project configured with the 9x compiler, built as far as it goes, the compile errors and the imports of what was built. CI does the same (job "Windows 98 toolchain and probe", artifact `ekron-realms-windows98-probe`), and the XP job lists what its package imports that 98 lacks.
5. **Data:** smaller textures and fewer props for low-memory machines.
