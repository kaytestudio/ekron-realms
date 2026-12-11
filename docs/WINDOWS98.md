# Windows 95, 98 and ME

`ekron-realms-<version>-windows-98.zip` is the game for Windows 9x. It is cross-built on Linux with an older compiler and checked against what Windows 98 SE exports, and its tests run under Wine. It hasn't been run on a real Windows 98 machine yet; reports are welcome (the log is `ekron-realms.log` next to the exe).

## What is in the zip

- `ekron-realms.exe`: the game on its own Win32 layer (`sys/win98/platform/Platform98Win32.cpp`): an ANSI window with a WGL context, keyboard and mouse from `WM_*` messages, the mouse look the Quake way (cursor back to the window centre every frame), sound through `waveOut`, joysticks through `joyGetPosEx`. It needs no DLL; `opengl32.dll` is loaded at run time, so a machine without OpenGL gets a message.
- `ekron-realms-sdl.exe` and `SDL.dll`: the same game on SDL 1.2 (`Platform98Sdl12.cpp`), for machines where the first one has no picture or sound.
- `realms_core.dll` and `realms_game.dll`: the Free Pascal core and the Quake 2 game, as in the other Windows packages.
- The assets, without the intro video (Media Foundation came with Vista), and `README-WINDOWS98.txt`.

Both exes need an OpenGL 1.1 driver. The game always uses the OpenGL 1.x renderer on 9x ([docs/CONTROLS.md](CONTROLS.md#opengl-1x)); the drivers of that time stop at OpenGL 2.0. Settings go to `Application Data\KayteStudio\EkronRealms` (`SHGetSpecialFolderPathA`), or a `user` folder next to the exe where that is missing (the first Windows 95).

## How the code builds for 9x

| Layer | Other builds | Windows 9x |
| :--- | :--- | :--- |
| Window, input, sound | SDL2 (needs XP) | `sys/win98/sdl2/SDL.h` declares the part of SDL2 the desktop client uses, with SDL2's types and values, so `sys/desktop` compiles unchanged. `sys/win98/platform/Sdl2Subset.cpp` implements it on one of the two platform layers above. `tests/realms/win98_sdl2_subset_test.cpp` checks it on a fake backend on every system. |
| C++ runtime | MinGW-w64, `std::thread`, `std::filesystem` | GCC 9.5 with the MinGW.org runtime (`msvcrt.dll`, the ANSI API). Its libstdc++ has no `std::thread`/`std::mutex` (win32 threads) and no `std::filesystem`; `sys/win98/compat` has small replacements on `CreateThread`, critical sections and the ANSI file functions, put in front of the compiler's headers. The code is built as gnu++17, because MinGW.org hides `_putenv` and `_findclose` under strict ISO mode. |
| Clocks | `std::chrono::steady_clock` | This libstdc++ has no monotonic clock: `steady_clock` would step with the system time (10 to 55 ms on 9x). `sys/win98/compat/ekron98_chrono.cpp` defines `steady_clock::now()` on `QueryPerformanceCounter` and `system_clock::now()` on `GetSystemTimeAsFileTime`, linked into every program. `std::random_device` is a fixed-seed generator here, so the network client's qport also mixes in the clock, as Quake 2 does. |
| Networking | `getaddrinfo` | `gethostbyname` (`realms/src/Net.cpp`). |
| Free Pascal | 3.2.2, i386-win32, `-CfSSE2` | The same compiler, with the RTL built with `SUPPORT_WIN95` and patched by `tools/docker/patch_fpc_win98.py`: `OpenThread` and `TryEnterCriticalSection` are looked up at run time, and `CreateFileW`, `LoadLibraryW`, `FormatMessageW`, `CharUpperBuffW`/`CharLowerBuffW`, `CompareStringW` and `GetLocaleInfoW` fall back to the A functions when they fail (they are stubs on 9x). The W imports stay in the DLLs, which is why the import check allows those seven. No `-CfSSE2`: SSE2 came with the Pentium 4, after most 98 machines, so floating point is x87 on both the Pascal and the C++ side. |
| Console output | `AttachConsole` (XP) | Looked up; without it the output goes to `ekron-realms.log`. |
| PE headers | 5.1 | 4.0 |

## Building

```bash
docker compose run --rm windows-98
# -> output/ekron-realms-<version>-windows-98.zip, output/windows98-report.txt
```

`tools/docker/windows-98.Dockerfile` builds binutils 2.32, GCC 9.5.0 and the MinGW.org runtime (WSL 5.4.2) for `i686-pc-mingw32` (`tools/docker/build_mingw98.sh`), SDL 1.2 (`build_sdl12.sh`) and the patched Free Pascal cross compiler (`build_fpc_cross.sh` with `FPC_WIN98=1`), with a Wine prefix set to Windows 98. The first build of the image takes a while. `cmake/toolchains/i686-pc-mingw32.cmake` is the CMake side; it turns `EKRON_WINDOWS_98` on.

The container runs `tools/build_windows_98.sh`. It builds and runs `tools/win98/probe.cpp`, builds the game, runs the tests under Wine and writes `output/windows98-report.txt` (compile errors, failing tests with their output, the imports of everything built). Then `tools/check_pe_imports.py --windows 98` checks what ships: it takes Windows XP's export lists, removes every function that [KernelEx](https://github.com/metaxor/KernelEx) had to add or stub for 98 SE and ME, accepts only DLLs that come with 98 SE and PE headers up to 4.10. Wine has the NT functions even when set to Windows 98, so only this check, or a real machine, shows what is missing. It also makes `ekron-realms-<version>-windows98-probe.zip` (the probe and `SDL.dll`): `probe98 > probe98.txt` on the machine should print `ok` on every line.

CI runs the same in the "Windows 98 package" job of `desktop-windows.yml`; a version tag adds the zip to the release.

## Known limits

- Untested on real hardware so far.
- Joysticks: X/Y is the left stick, Z/R the right one, the hat the d-pad, buttons 1-4 A B X Y and 5-6 the shoulders. With 10 or more buttons, 7-8 are the triggers, 9 back and 10 start (the usual DirectInput pad); with fewer, 7 is back and 8 start.
- The mouse wheel needs Windows 98 (`WM_MOUSEWHEEL`); the first Windows 95 has none.
- The city models and textures load into memory together; a typical 98 PC (64 to 256 MB) may be short of memory.
