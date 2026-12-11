# Building Ekron Realms

How to build the desktop client on macOS, Windows, Linux and aarch64 handhelds, and where to look for Android and iOS. Everything is one CMake project.

- [Requirements](#requirements)
- [Quick start](#quick-start)
- [macOS](#macos)
- [Windows 11](#windows-11)
- [Handhelds (Anbernic RG40XXH, PortMaster)](#handhelds-anbernic-rg40xxh-portmaster)
- [Linux](#linux)
- [Options and targets](#options-and-targets)
- [Free Pascal programs and tools](#free-pascal-programs-and-tools)
- [Android and iOS](#android-and-ios)
- [Realms Engine (Pascal core + C++ bridge)](#realms-engine-pascal-core--c-bridge)
- [Tests](#tests)
- [Packages and releases](#packages-and-releases)
- [Troubleshooting](#troubleshooting)

---

## Requirements

- CMake 3.16 or newer and a C++17 compiler (Clang, GCC, MinGW-w64 or Visual Studio 2022)
- SDL2 with its development files
- Ninja (optional, faster than make)
- Free Pascal 3.2 or newer (optional). Without it you only get the C++ client: it uses the C++ reference core instead of the Pascal one, Quake 2 maps open but the Quake 2 game code doesn't run, and there is no `realms-pascal` or `realms-launcher`.
- Lazarus (optional), only for `lazbuild` and the `.lpi` projects. CMake doesn't use it.

### On macOS

```bash
brew install cmake ninja sdl2 fpc
```

This is what CI installs. The intro video plays through AVFoundation, so nothing else is needed.

### On Windows 11

The desktop client builds with MinGW-w64 from [MSYS2](https://www.msys2.org/) (the toolchain of the release package) or with Visual Studio 2022. See [Windows 11](#windows-11) below.

1. A C++ toolchain: MSYS2 (in a **UCRT64** shell: `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja`), or Visual Studio 2022 with *Desktop development with C++* (it includes CMake)
2. SDL2: the official development package from the [SDL 2 releases](https://github.com/libsdl-org/SDL/releases): `SDL2-devel-2.x.y-mingw.tar.gz` for MinGW, `SDL2-devel-2.x.y-VC.zip` for Visual Studio
3. Optional, for the Free Pascal Realms core and the Quake 2 game module: [Lazarus](https://www.lazarus-ide.org/index.php?page=downloads) 64-bit (includes FPC; default location `C:\lazarus`), or FPC standalone from [FreePascal.org](https://www.freepascal.org/download.html)

### On Debian and Ubuntu

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config \
  libsdl2-dev libgl1-mesa-dev libssl-dev fpc fp-units-fcl file dpkg-dev \
  libavformat-dev libavcodec-dev libswscale-dev libswresample-dev
sudo apt-get install -y lazarus   # optional, for lazbuild
```

`fpc` is only needed for the Pascal core, the game module and `realms-pascal`; `libssl-dev` only for the online presence client; the FFmpeg packages only for the intro video (`intro.mp4` at startup; without them the game starts straight away). macOS plays the intro through AVFoundation and needs nothing extra.

### On Fedora

```bash
sudo dnf install gcc-c++ cmake ninja-build SDL2-devel mesa-libGL-devel openssl-devel fpc
```

### On Arch Linux

```bash
sudo pacman -S --needed base-devel cmake ninja sdl2-compat openssl fpc
```

CI only builds on Debian and Ubuntu, so the Fedora and Arch package lists aren't tested. Add FFmpeg's development packages for the intro video.

---

## Quick start

```bash
git clone https://github.com/kaytestudio/ekron-realms.git
cd ekron-realms
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure    # optional
```

Then run it from the repository root:

| OS | Command |
| :--- | :--- |
| Linux | `./build/ekron-realms` |
| macOS | `open build/EkronRealms.app`, or `build/EkronRealms.app/Contents/MacOS/EkronRealms` to see the log |
| Windows | `.\build\ekron-realms.exe` (`.\build\Release\ekron-realms.exe` with Visual Studio) |

A build-tree client finds its assets in `sys/android/app/src/main/assets` by itself. `--assets <dir>` or `EKRON_ASSETS_DIR` points it somewhere else. `--help` lists the other flags, and [docs/CONTROLS.md](docs/CONTROLS.md) has the controls and console commands.

For Quake 2 maps, copy Quake 2's `baseq2` folder (with `pak0.pak`) into the user data folder (below) or pass `--quake2 <dir>`, then start with `+map base1`. `--engine-info` shows which core, game module and Quake 2 data were found.

| OS | User data (settings, saves, demos, `baseq2/`) |
| :--- | :--- |
| Linux | `~/.local/share/KayteStudio/EkronRealms/` |
| macOS | `~/Library/Application Support/KayteStudio/EkronRealms/` |
| Windows | `%APPDATA%\KayteStudio\EkronRealms\` |

---

## macOS

```bash
brew install cmake ninja sdl2 fpc
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(sysctl -n hw.ncpu)"
open build/EkronRealms.app
```

The build makes `build/EkronRealms.app`:

- `Contents/MacOS/EkronRealms`: the game. With Free Pascal, also `realms-pascal` and `realms-launcher`.
- `Contents/Frameworks/`: with Free Pascal, `librealms_core.dylib`, `librealms_game.dylib` (the Quake 2 game module) and `libekron_sandbox.dylib`.
- `Contents/Resources/`: the assets and the intro video.

To see the log, start the program inside the app from a terminal:

```bash
build/EkronRealms.app/Contents/MacOS/EkronRealms
build/EkronRealms.app/Contents/MacOS/EkronRealms --quake2 ~/quake2 +map base1
```

Some things to know:

- **SDL2 isn't bundled.** The app uses Homebrew's SDL2, so it only runs on a Mac that has it. To give the app to someone else, copy `libSDL2` (and `libSDL3`, which Homebrew's SDL2 now loads) into `Contents/Frameworks`, point the binaries at them with `install_name_tool`, and sign the app. The "Bundle SDL2 framework library and ad-hoc sign .app" step of `.github/workflows/desktop-macos.yml` does all of that, and ends with `codesign --force --deep --sign - build/EkronRealms.app`.
- **Apple Silicon and Intel.** CI builds on Apple Silicon (`macos-26`), for the Mac's own architecture. An Intel Mac with the Intel Homebrew should build the same way, but CI doesn't test it. See [Wrong architecture](#wrong-architecture-on-macos) if Free Pascal targets the wrong one.
- **Downloaded releases.** `ekron-realms-<version>-macos-unsigned.app.zip` from the [releases](https://github.com/kaytestudio/ekron-realms/releases) is that same app with SDL2 bundled. It is only ad-hoc signed and not notarised, so the first time, right-click the app and choose **Open**, or run `xattr -dr com.apple.quarantine EkronRealms.app`.
- **Packages.** `cpack` in `build/` makes a `.dmg` and a `.tar.gz` of the app. They don't include SDL2 either; the releases zip the bundled app instead.

---

## Windows 11

The native C++ client (`ekron-realms.exe`, SDL2 + OpenGL) runs on 64-bit Windows 10 and 11, x64 and ARM64. CI (`.github/workflows/desktop-windows.yml`) builds it on Windows Server 2025, the server edition of Windows 11 24H2, with both toolchains below, and makes the release ZIP with MinGW. A 32-bit build for Windows XP and later is cross-built on Linux, see [Windows XP and Vista (32-bit)](#windows-xp-and-vista-32-bit).

### MinGW-w64 (MSYS2 UCRT64)

In an MSYS2 **UCRT64** shell, with the SDL2 MinGW package unpacked to `C:/SDL2` and, optionally, Lazarus in `C:\lazarus`:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSDL2_DIR=C:/SDL2/cmake \
  -DFPC_EXECUTABLE=C:/lazarus/fpc/3.2.2/bin/x86_64-win64/fpc.exe   # optional
cmake --build build
ctest --test-dir build --output-on-failure
./build/ekron-realms.exe
```

`ekron-realms.exe` links the C++ runtime statically; `SDL2.dll` is copied next to it, and FPC (when found) adds `realms_core.dll` and `realms_game.dll`, so the build folder runs as is.

### Visual Studio 2022

From a Developer PowerShell, with the SDL2 VC package unpacked to `C:\SDL2`:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DSDL2_DIR=C:/SDL2/cmake
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\ekron-realms.exe
```

The Visual C++ runtime is linked statically (`/MT`), so the exe does not need the VC++ redistributable. The Free Pascal DLLs can be built by the same configure step when `FPC_EXECUTABLE` is set (or `fpc` is on `PATH`).

### Windows notes

- **Package**: `cpack -G ZIP` (the default generator on Windows) makes `ekron-realms-<version>-windows-x64.zip` (`-windows-arm64.zip` from an ARM64 build), a portable folder with `ekron-realms.exe`, `SDL2.dll`, the Free Pascal DLLs and `assets\`. Unzip it anywhere; there is no installer.
- **User data** (saves, settings): `%APPDATA%\KayteStudio\EkronRealms\`. Quake 2's `baseq2` folder (with `pak0.pak`) is found there or in `assets\`, or pass `--quake2 <dir>` / `EKRON_QUAKE2_DIR`; `--engine-info` shows what is found.
- **Intro video**: decoded by Media Foundation, part of Windows. Windows N editions need Microsoft's *Media Feature Pack* (Settings > Apps > Optional features); without it the game starts without the intro.
- **Console output**: the exe is a GUI program (no console window from Explorer). Started from Command Prompt, PowerShell or Windows Terminal, `--help`, `--version`, `--engine-info` and the log print to that window.
- **Not on Windows**: the Free Pascal launcher programs (`realms-launcher`, `realms-pascal`, which use the Unix sys layer) and the experimental online presence (POSIX sockets + OpenSSL). The legacy `sys/win32` and `sys/win64` Pascal sources are not built.
- **SmartScreen**: the release exe is not code-signed, so Windows may warn on first start: **More info**, then **Run anyway**.

### Windows 11 on ARM (ARM64)

The same client builds natively for ARM64 (Snapdragon X and other ARM64 PCs) with LLVM-MinGW, in an MSYS2 **CLANGARM64** shell (`pacman -S mingw-w64-clang-aarch64-clang mingw-w64-clang-aarch64-cmake mingw-w64-clang-aarch64-ninja`). The SDL2 MinGW package has no ARM64 build, so build SDL2 from its source release first:

```bash
cmake -S SDL2-2.32.10 -B sdl2-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=C:/SDL2-arm64 -DSDL_STATIC=OFF -DSDL_TEST=OFF
cmake --build sdl2-build && cmake --install sdl2-build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSDL2_DIR=C:/SDL2-arm64/lib/cmake/SDL2 -DENABLE_FPC_CLIENT=OFF \
  -DFPC_EXECUTABLE=C:/fpc-aarch64/bin/ppcrossa64.exe   # optional: realms_core.dll and realms_game.dll
cmake --build build
(cd build && cpack)   # build/ekron-realms-<version>-windows-arm64.zip
```

No Free Pascal release targets aarch64-win64 yet (3.2.4 included), and programs from the aarch64-win64 compiler on Free Pascal's main branch still crash at startup (tried at `37918075`: even an empty program). The `windows-arm64-zip` job in `desktop-windows.yml` (GitHub's `windows-11-arm` runner) therefore builds the compiler from [Tino Teuber's fork](https://gitlab.com/tino-teuber/fpc-source) of main, which carries the aarch64-win64 fixes, at a pinned commit. It uses the Lazarus x86_64 compiler, which runs under Windows 11's x64 emulation: `make -C compiler cycle CPU_TARGET=aarch64 OS_TARGET=win64 BINUTILSPREFIX= NoNativeBinaries=1` makes the cross compiler `ppcrossa64.exe`, an x86_64 program, and then `make -C rtl all FPC=<ppcrossa64.exe> CPU_TARGET=aarch64 OS_TARGET=win64 BINUTILSPREFIX=` builds the RTL. Both need clang on `PATH` as the assembler. An `fpc.cfg` next to `ppcrossa64.exe` holding `-Fu<the RTL units>` is all the core and the game module need. Before building the game, the job checks that the compiler's programs run and that one of its DLLs loads into a clang program and handles a Pascal exception. In an MSYS2 shell, set `MSYS2_ARG_CONV_EXCL='*'` before running the compiler by hand, or MSYS2 rewrites `-FuC:/...` arguments. Without `FPC_EXECUTABLE`, the build uses the C++ reference core, and map mode runs without the game.

### Windows XP and Vista (32-bit)

A 32-bit build (`ekron-realms-<version>-windows-x86.zip`) runs on Windows XP SP3, Vista and every later 32- or 64-bit Windows. It is cross-built on Linux, in a container that also runs the tests under 32-bit Wine. Without OpenGL 3.3 drivers (GeForce 8, Radeon HD 2000 or newer) the game falls back to its OpenGL 1.x renderer, with simpler lighting ([docs/CONTROLS.md](docs/CONTROLS.md#opengl-1x)); the processor needs SSE2. The intro video needs Windows 7's Media Foundation, so on XP and Vista the game starts without it. Windows 95, 98 and ME have a build of their own, below.

With Docker (Docker Desktop on macOS and Windows, or Docker Engine on Linux), from the repository root:

```bash
docker compose run --rm windows-x86
# -> build-windows-x86/ (build tree), output/ekron-realms-<version>-windows-x86.zip
```

Without Compose:

```bash
docker build --platform linux/amd64 -t ekron-windows-x86 -f tools/docker/windows-x86.Dockerfile tools/docker
docker run --rm --platform linux/amd64 -v "$PWD:/src" ekron-windows-x86
```

The image is always `linux/amd64`, because Wine runs 32-bit Windows programs only on x86. On an Apple Silicon Mac, Docker Desktop emulates it (Rosetta or QEMU): slower, but it works. Building the image the first time takes a while, since it compiles the Free Pascal cross compiler.

What is in the image (`tools/docker/windows-x86.Dockerfile`):

- MinGW-w64 GCC for i686 with the posix thread model, and winpthreads rebuilt for XP (Ubuntu's calls `GetTickCount64`, which XP doesn't have)
- Free Pascal 3.2.2 and its i386-win32 cross compiler (`ppcross386`), built from the Free Pascal sources, for `realms_core.dll` and `realms_game.dll`
- SDL2's official MinGW package in `/opt/SDL2`
- Wine with a 32-bit prefix set to Windows XP, and 32-bit GStreamer for Wine's Media Foundation

The container runs `tools/build_windows_x86.sh`, which works on any Linux with the same tools. It configures with `cmake/toolchains/i686-w64-mingw32.cmake`, builds, checks the imports, runs `ctest` (each test program through Wine, set as the toolchain's `CMAKE_CROSSCOMPILING_EMULATOR`) and runs `cpack -G ZIP`. Environment variables: `BUILD_DIR`, `OUTPUT_DIR`, `SDL2_DIR`, `BUILD_TYPE`, `SKIP_TESTS=1` and `CMAKE_FLAGS`. To run the game itself under Wine from the container, which needs an X display, use `wine build-windows-x86/ekron-realms.exe`.

Wine has the newer Windows functions, so a test passing under Wine doesn't show that XP would load the program. `tools/check_pe_imports.py --windows xp <files>` does: it reads every import of the exe and the DLLs and looks it up in ReactOS's export lists (Windows Server 2003), less what XP doesn't have, and checks the PE header's OS version. `--windows vista` or `7` checks against a later Windows.

Two CMake settings do the XP part:

- `EKRON_WINDOWS_XP` (on by default in 32-bit MinGW builds) builds against XP's Windows headers (`_WIN32_WINNT=0x0501`), marks the exe and DLLs for Windows 5.1 and uses SSE2 for floating point.
- `FPC_TARGET_FLAGS` selects Free Pascal's target in a cross build (`-Twin32 -Pi386` here, set automatically from the toolchain). 32-bit Free Pascal code also gets `-CfSSE2`, so its floating point matches the C++ side.

The `windows-x86-zip` job in `desktop-windows.yml` builds the same container on GitHub's Ubuntu runner, and `windows-x86-run` starts the package on Windows Server 2025 (as a 32-bit program under WoW64).

### Windows 95, 98 and ME

`ekron-realms-<version>-windows-98.zip` is built with GCC 9.5 and the MinGW.org runtime, a patched Free Pascal RTL and its own platform layer instead of SDL2 (plus a second exe on SDL 1.2). It always uses the OpenGL 1.x renderer and has no intro video.

```bash
docker compose run --rm windows-98
# -> output/ekron-realms-<version>-windows-98.zip, output/windows98-report.txt
```

[docs/WINDOWS98.md](docs/WINDOWS98.md) has the details: what is in the zip, what changes in the code for 9x, the container and the import check.

---

## Handhelds (Anbernic RG40XXH, PortMaster)

The desktop client also runs on aarch64 Linux handhelds that have only OpenGL ES and a gamepad, such as the Anbernic RG40XXH (Allwinner H700, Mali-G31, 640x480), packaged as a [PortMaster](https://portmaster.games/) port. `-DEKRON_GLES=ON` makes OpenGL ES 3.0 the first choice (the desktop builds try OpenGL 3.3 Core first and fall back to ES); `EKRON_GLES=1` or `EKRON_GLES=0` in the environment overrides it in any build. On an aarch64 Linux machine or container, preferably with glibc 2.35 or older (Ubuntu 22.04) so the binary runs on the handheld firmwares:

```bash
sudo apt-get install build-essential cmake ninja-build libsdl2-dev fpc zip
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DEKRON_GLES=ON -DEKRON_INTRO_VIDEO=OFF -DENABLE_FPC_CLIENT=OFF
cmake --build build
tools/make_portmaster_zip.sh build ekron-realms-portmaster-aarch64.zip
```

`tools/make_portmaster_zip.sh` installs the build into `ekronrealms/` (`bin/`, `lib/ekron-realms/`, `share/ekron-realms/`) and adds the two launch scripts, `port.json`, `README.md` and `gameinfo.xml` from `sys/portmaster/`, plus the licenses. The package uses the firmware's SDL2 and GLES driver and bundles neither. **Ekron Realms** starts the city; **Ekron Realms - Quake 2** starts `base1` with the `pak0.pak` copied to `ports/ekronrealms/baseq2/`. Settings and saves go to `ports/ekronrealms/conf/`. CI: `.github/workflows/handheld-portmaster.yml` (Ubuntu 22.04 on an ARM64 runner) checks the shaders as GLSL ES 3.00, builds, tests and checks the package. The gamepad controls are in [docs/CONTROLS.md](docs/CONTROLS.md#gamepad).

---

## Linux

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
./build/ekron-realms
```

- `sudo cmake --install build` installs `ekron-realms` (with a `realms` symlink) in `bin/`, the assets in `share/ekron-realms/`, a desktop entry and an icon. With Free Pascal, it also installs `realms-pascal` and `realms-launcher` in `bin/`, and the Pascal libraries and `libekron_sandbox.so` in `lib/ekron-realms/`.
- `cd build && cpack` makes a `.deb` and a `.tar.gz`. The `.deb` always installs under `/usr`.
- With the FFmpeg development packages, the intro video plays at startup. Without them CMake says so and the game starts without it.

---

## Options and targets

### CMake options

| Option | Default | |
| :--- | :--- | :--- |
| `CMAKE_BUILD_TYPE` | none | `Release` is what CI and the packages use; `Debug` for debugging. Only the C++ code follows it: the Pascal libraries are always built with `-O2` (and stripped, except on macOS). |
| `ENABLE_DESKTOP_SANDBOX` | `ON` | the desktop client (needs SDL2) |
| `ENABLE_PASCAL_CORE` | `ON` | `librealms_core`, when `fpc` is found |
| `ENABLE_GAME_MODULE` | `ON` | `librealms_game`, the Quake 2 game module, when `fpc` is found |
| `ENABLE_FPC_CLIENT` | `ON` | `realms-pascal`, `libekron_sandbox` and `realms-launcher`, when `fpc` is found |
| `EKRON_INTRO_VIDEO` | `ON` | play `intro.mp4` at startup |
| `EKRON_REQUIRE_INTRO_VIDEO` | `OFF` | fail instead of building without the intro (CI turns it on) |
| `EKRON_GLES` | `OFF` | try OpenGL ES 3.0 before OpenGL 3.3 Core (handhelds) |
| `ENABLE_KCC` | `OFF` | build [KCC](#kcc-kayte-c-compiler) |
| `ENABLE_EXTERNAL_TOOLS` | `OFF` | also fetch KayteIDE |
| `FPC_EXECUTABLE` | found on `PATH` | the Free Pascal compiler to use |
| `SDL2_DIR` | | SDL2's CMake folder, when CMake doesn't find SDL2 by itself (Windows) |

### Targets

`cmake --build build` builds everything, tests included. To build one thing, add `--target <name>`:

| Target | Builds |
| :--- | :--- |
| `ekron-realms` | the desktop client (`EkronRealms.app` on macOS) |
| `realms_pascal_core` | `librealms_core` |
| `realms_game_module` | `librealms_game` |
| `realms_pascal_client` | `realms-pascal` and `libekron_sandbox` |
| `realms_launcher_fpc` | `realms-launcher` |
| `kcc` | KCC, with `-DENABLE_KCC=ON` |
| `clean` | removes what was built; `rm -rf build` starts over |

The `Makefile` wraps the same build: `make`, `make test`, `make run`, `make pascal`, `make game`, `make package`, `make install`, `make distclean`. `make help` lists its variables (`BUILD_DIR`, `BUILD_TYPE`, `CMAKE_FLAGS`, `LAZBUILD`, `PREFIX`...).

---

## Free Pascal programs and tools

### Free Pascal client (`realms-pascal`)

`Projects/realms.lpr` builds `realms-pascal`, a Free Pascal program with the Pascal Realms core (`realms/pascal`) compiled in. It runs the C++ desktop sandbox, built a second time as a shared library (`libekron_sandbox.so` / `.dylib`, entry point `ekron_sandbox_run()` in `sys/desktop/ekron_sandbox.h`). Window, input, OpenGL and audio therefore use SDL2 from C++. The sandbox gets the core's `realms_pascal_get_api` table directly, origin `linked`, instead of loading `librealms_core`. CMake builds it with `-DENABLE_FPC_CLIENT=ON` when `fpc` is found (target `realms_pascal_client`):

| | Program | Sandbox library |
| :--- | :--- | :--- |
| Linux build tree | `build/realms-pascal` | `build/libekron_sandbox.so` (RUNPATH `$ORIGIN`) |
| `.deb` | `/usr/bin/realms-pascal` | `/usr/lib/ekron-realms/libekron_sandbox.so` |
| macOS | `EkronRealms.app/Contents/MacOS/realms-pascal` | `EkronRealms.app/Contents/Frameworks/libekron_sandbox.dylib` |

```bash
cmake -S . -B build -DENABLE_FPC_CLIENT=ON && cmake --build build
build/realms-pascal --engine-info     # Core: pascal-quake2 (Free Pascal) / Origin: linked
build/realms-pascal                   # the game
```

The other ways to build it all produce the same `build/realms-pascal`. Each one first builds `libekron_sandbox` with CMake in `<repo>/build`; `Projects/build_sandbox.sh` does that and configures the build directory if needed:

| Entry point | Command |
| :--- | :--- |
| Lazarus | Open `Projects/realms.lpi` (or the root `realms.lpi`) and press Build, or run `lazbuild Projects/realms.lpi`. Its "Execute before" step runs `Projects/build_sandbox.sh`, which also builds the Quake 2 game module (`build/librealms_game.so`). `game/realms_game.lpi` builds only the game module. |
| Makefile | `make pascal` (or `make lazarus` for lazbuild), `make game` for the game module. `make`, `make test`, `make run`, `make run-pascal`, `make package` and `make install` wrap the CMake build. |
| Plain fpc | `Projects/build_sandbox.sh && fpc @realms-fpc.cfg Projects/realms.lpr` |
| Docker / Jenkins | `docker build -t ekron-builder .` runs the CMake build, CTest and CPack on Ubuntu 24.04. `docker compose up` (or the `Jenkinsfile`) copies the `.deb` and the binaries to `./output`. |

The CI workflow `build-entry-points.yml` runs all of them. The old Quake 2 client is kept as `Projects/realms_q2legacy.lpr` / `Projects/realms_q2legacy.lpi`, which used to be `realms.lpr` / `realms.lpi`. It does not build: six `sys/linux` units it names don't exist, and the engine units don't compile together yet.

### Pascal SDL2 Units and Other Submodules

The legacy Free Pascal sys layer (`sys/mac/sys_mac.pas`, `Projects/realms_q2legacy.lpi`) uses the SDL2 units in `tools/SDL2-for-Pascal`. That folder, `tools/SDL3-for-Pascal` and `ide` (KayteIDE) are git submodules. The desktop C++ client, `realms-pascal`, the launcher and the Realms core don't need them. Fetch the SDL2 units with:

```bash
git submodule update --init tools/SDL2-for-Pascal
# or everything: git submodule update --init
```

Units listed with `in '...'` resolve from the directory fpc runs in. `Projects/realms_q2legacy.lpr` and `realms_q2legacy.lpi` compile from `Projects/`. `tests/pascal/sdl2_sys_smoke.lpr` uses SDL2 the same way `sys_mac.pas` does, and the desktop CI builds and runs it:

```bash
cd Projects
fpc -Mobjfpc -FU/tmp/sdl2u -FE/tmp/sdl2u ../tests/pascal/sdl2_sys_smoke.lpr   # macOS: add -Fl$(brew --prefix sdl2)/lib
/tmp/sdl2u/sdl2_sys_smoke
```

### KCC (Kayte C Compiler)

`-DENABLE_KCC=ON` builds [KCC](https://github.com/kaytestudio/kcc) as part of the build. CMake uses `tools/kcc` if you already cloned it there:

```bash
git clone https://github.com/kaytestudio/kcc.git tools/kcc
```

Otherwise it clones it there for you. Only the `kcc` compiler is built, in `<build>/kcc/bin/kcc`, with KCC's GCC SH-2 cross-compiler and Saturn tools switched off. `-DENABLE_EXTERNAL_TOOLS=ON` also fetches KayteIDE.

```bash
cmake -S . -B build -DENABLE_KCC=ON
cmake --build build --target kcc
build/kcc/bin/kcc --version
```

`KCC_REPO`, `KCC_GIT_TAG` (default `main`) and `KCC_SOURCE_DIR` override the source. The `clean-kcc` target deletes the checkout and the build.

---

## Android and iOS

Android needs JDK 17, Android SDK 34 (`build-tools;34.0.0`), NDK `26.1.10909125` and CMake `3.22.1`:

```bash
cd sys/android && ./gradlew :app:assembleDebug
# -> sys/android/app/build/outputs/apk/debug/app-debug.apk
```

iOS: open `sys/ios/realms/realms.xcodeproj` in Xcode and build the `realms iOS` scheme. An unsigned archive from the command line:

```bash
xcodebuild archive -project sys/ios/realms/realms.xcodeproj -scheme "realms iOS" \
  -configuration Debug -destination generic/platform=iOS -sdk iphoneos \
  -archivePath /tmp/ekron-ios-sandbox.xcarchive DEVELOPMENT_TEAM= CODE_SIGN_STYLE=Manual \
  CODE_SIGN_IDENTITY= CODE_SIGNING_REQUIRED=NO CODE_SIGNING_ALLOWED=NO AD_HOC_CODE_SIGNING_ALLOWED=YES
```

---

## Realms Engine (Pascal core + C++ bridge)

The sandbox runs on the Realms Engine (see [`realms/README.md`](realms/README.md)). It is built as follows:

- `realms_engine` is a static C++ library and is always built. It contains the bridge, the `realms::Engine` facade and the C++ reference core.
- `realms_pascal_core` is built when `fpc` is found and `-DENABLE_PASCAL_CORE=ON` (the default). It compiles `realms/pascal/realms_core.lpr` into `librealms_core.so`/`.dylib`:
  - in a build-tree run, next to `ekron-realms`;
  - in the macOS `.app`, in `EkronRealms.app/Contents/Frameworks/`;
  - in the `.deb`, under `/usr/lib/ekron-realms/`.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_PASCAL_CORE=ON
cmake --build build
./build/ekron-realms --engine-info                    # which core is active
REALMS_CORE=pascal ./build/ekron-realms --headless-smoke
ctest --test-dir build -R realms --output-on-failure  # bridge conformance (C++ and Pascal)
```

For Android `jniLibs` and the iOS static archive, use `realms/pascal/build_core.sh android-aarch64|android-armv7|android-x86_64|ios-arm64`. Without a Pascal core, every platform falls back to the C++ reference core. `build_core.sh game-android-aarch64|game-android-armv7|game-android-x86_64` puts the Quake 2 game module (`librealms_game.so`) into the same `jniLibs/<abi>` folders, and `ios-arm64` (like `macos-arm64-static`) also writes `librealms_game.a`, which the generated xcconfig links with `REALMS_GAME_STATIC=1`.

- `realms_game_module` is built when `fpc` is found and `-DENABLE_GAME_MODULE=ON` (the default). It compiles the Quake 2 game module, `game/realms_game.lpr` (the Free Pascal gamex86 port), into `librealms_game.so`/`.dylib`, installed next to `librealms_core` in the same three places. `realms::GameServer` (part of `realms_quake2`, the Quake 2 module that the desktop, Android and iOS sandboxes link) loads it when a BSP map is opened, so maps run the Quake 2 game (items, doors, triggers, monsters, weapons) on whichever core is active. `make game` and `lazbuild game/realms_game.lpi` build the same library; `REALMS_GAME_LIBRARY=/path/librealms_game.so` overrides the search; the `sv_game 0` cvar turns the game off (map mode then only walks the map).

```bash
cmake --build build --target realms_game_module
./build/ekron-realms --engine-info                    # Game: …/librealms_game.so (Quake 2 game API 3)
./build/ekron-realms --quake2 ~/quake2 +map base1    # needs maps/base1.bsp, e.g. from ~/quake2/baseq2/pak0.pak
./build/ekron-realms --engine-info --quake2 ~/quake2  # Quake 2: …/baseq2 (pak0.pak, …)
ctest --test-dir build -R game --output-on-failure    # realms_game_server_native / _pascal, realms_game_effects
ctest --test-dir build -R map_lighting --output-on-failure   # realms_map_lighting (BSP lightmaps)
ctest --test-dir build -R quake2_module --output-on-failure  # realms_quake2_module_native / _pascal (Quake2Module + Quake2View)
ctest --test-dir build -R q2_compiled --output-on-failure    # realms_q2_compiled_map_native / _pascal (a qbsp3/qrad3 map)
tools/build_q2_test_map.sh                                   # rebuilds tests/realms/maps/q2room.bsp (curl, make, cc)
ctest --test-dir build -R sample_map --output-on-failure     # realms_sample_map_native / _pascal (the shipped courtyard.glb)
python3 tools/build_sample_map.py                            # rebuilds assets maps/courtyard.glb and env/courtyard_*.tga
```

`realms/src/GameEffectTables.inc` is generated and committed. It holds the byte directions and the monster muzzle flashes used by the client effects. If `game/m_flash.pas` or `engine/client/cl_fx.pas` changes, regenerate it with `python3 tools/gen_game_effect_tables.py` (plain Python 3, no packages needed).

---

## Tests

```bash
ctest --test-dir build --output-on-failure          # everything
ctest --test-dir build -R game --output-on-failure  # only the tests whose names match
ctest --test-dir build -j8                          # in parallel
```

Tests that need the Pascal core or the game module are only added when Free Pascal is found. CI also runs these checks:

```bash
python3 tools/validate_i18n.py              # translations
python3 tools/validate_ios_shaders.py       # Metal shaders
python3 tools/validate_android_shaders.py   # needs glslangValidator (glslang-tools)
python3 tools/validate_desktop_shaders.py   # needs glslangValidator (glslang-tools)
python3 -m unittest discover -s tests/network
```

---

## Packages and releases

`cpack` in the build directory makes the packages for the OS it runs on:

| OS | Packages |
| :--- | :--- |
| Linux | `.deb` and `.tar.gz` |
| macOS | `.dmg` and `.tar.gz` (without SDL2, see [macOS](#macos)) |
| Windows | `ekron-realms-<version>-windows-x64.zip`, `-windows-arm64.zip` or `-windows-x86.zip` |

### Releases

Pushing a tag that starts with `v` (for example `git tag v1.0.0 && git push origin v1.0.0`, or `gh release create v1.0.0`) runs `.github/workflows/release.yml`. It builds the packages with the regular CI workflows and attaches them to the tag's GitHub release:

| File | From |
| :--- | :--- |
| `ekron-realms-<version>-linux-amd64.deb` | `desktop-debian.yml` |
| `ekron-realms-<version>-macos-unsigned.app.zip` | `desktop-macos.yml` (ad-hoc signed, not notarised) |
| `ekron-realms-<version>-android-debug.apk` | `android-sandbox.yml` (debug key) |
| `ekron-realms-<version>-ios-debug-unsigned.ipa` | `ios-sandbox.yml` (unsigned) |
| `ekron-realms-<version>-windows-x64.zip` | `desktop-windows.yml` (MinGW-w64; exe not code-signed) |
| `ekron-realms-<version>-windows-arm64.zip` | `desktop-windows.yml` (LLVM-MinGW + Free Pascal aarch64-win64, Windows 11 on ARM; exe not code-signed) |
| `ekron-realms-<version>-windows-x86.zip` | `desktop-windows.yml` (MinGW-w64 i686 + Free Pascal i386-win32 in a Linux container, Windows XP SP3 and later; exe not code-signed) |
| `ekron-realms-<version>-portmaster-aarch64.zip` | `handheld-portmaster.yml` (PortMaster port: Anbernic RG40XXH and other aarch64 handhelds) |
| `SHA256SUMS.txt` | checksums of the eight |

A release that already exists keeps its notes and gets the files (re-running replaces them). Otherwise the workflow creates the release with install notes and generated release notes, as a pre-release when the version has a suffix (`v1.1.0-rc1`). Tag pushes don't trigger the six build workflows on their own, so each tag is built once. The workflow warns when the tag differs from `project(EkronRealms VERSION ...)` in `CMakeLists.txt`. That project version is also the version inside every package: the desktop builds, the Android `versionName` (with `versionCode` = x·10000 + y·100 + z, read by `sys/android/app/build.gradle.kts`) and the iOS `MARKETING_VERSION` (passed by `ios-sandbox.yml`). The Android and iOS workflows check it in the built app, so bump it in `CMakeLists.txt` only.

---

## Troubleshooting

### Free Pascal isn't found

CMake prints `Free Pascal Compiler (fpc) not found; Realms will use its C++ reference core.` and builds the C++ client only. Install `fpc`, or point CMake at it:

```bash
cmake -S . -B build -DFPC_EXECUTABLE=/path/to/fpc
fpc -iV    # the version, 3.2 or newer
```

### SDL2 isn't found

CMake stops with `SDL2 development headers/libraries not found`. Install SDL2's development package (`libsdl2-dev`, `brew install sdl2`), or on Windows pass `-DSDL2_DIR=<SDL2>/cmake`.

### Maps open but nothing happens in them

No doors, items or monsters means the Quake 2 game module wasn't loaded. `--engine-info` should print a `Game:` line ending in `(Quake 2 game API 3)`. If it doesn't, build it (`cmake --build build --target realms_game_module`, which needs Free Pascal), or point to it with `REALMS_GAME_LIBRARY=/path/to/librealms_game.so`. Check that `sv_game` isn't `0`.

### macOS says the app is damaged or can't be opened

The release app isn't notarised. Right-click it and choose **Open**, or run `xattr -dr com.apple.quarantine EkronRealms.app`.

### Wrong architecture on macOS

Free Pascal and Homebrew have to target the same architecture as the Mac:

```bash
uname -m   # arm64 or x86_64
fpc -iTP   # the processor Free Pascal targets: aarch64 or x86_64
fpc -iTO   # the OS it targets: darwin
```

If they don't match, install Free Pascal (and Homebrew) for the Mac's architecture.

### `lazbuild` isn't found

Lazarus is only needed for `make lazarus` and the `.lpi` projects. Add it to `PATH`, or pass it to make:

```bash
make lazarus LAZBUILD=/path/to/lazbuild
```

### Building `realms-pascal` with fpc directly

To see Free Pascal's own errors, build `libekron_sandbox` first, then the program, from the repository root:

```bash
Projects/build_sandbox.sh
fpc @realms-fpc.cfg Projects/realms.lpr
```

---

## Layout

```
CMakeLists.txt, Makefile    the build
cmake/                      Find modules (FPC, SDL2, Lazarus, KCC, KayteIDE)
realms/                     Realms engine: C ABI, C++ side, Pascal core
game/                       Quake 2 game module (Free Pascal)
sys/desktop/                desktop client (macOS, Windows, Linux, handhelds)
sys/android/, sys/ios/      mobile clients; sys/android/app/src/main/assets holds the shared assets
sys/portmaster/             PortMaster port files
Projects/                   Free Pascal programs and Lazarus projects
server/                     presence relay (Python)
tests/, tools/, docs/
```

When something doesn't build, open an issue with your OS, `cmake --version`, `fpc -iV` (if you use Free Pascal) and the full CMake output.
