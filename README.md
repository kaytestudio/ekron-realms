# Ekron Realms

A first-person city sandbox: walk an abandoned street, build with walls, furniture and props, carry things with a gravity gun, drive a UAZ-469 and fly an FPV drone. The game runs from the same C++17 code on Linux, macOS, Windows, Android, iOS and aarch64 handhelds like the Anbernic RG40XXH.

Under it is [Realms](realms/README.md): Quake 2's `qcommon` layer as a Free Pascal library behind a C ABI (with a C++ fallback). It also loads Quake 2 maps and runs the Pascal port of the Quake 2 game code (`game/`), with Quake 2's deathmatch and coop over the network, demos and console settings. You need your own Quake 2 data (`baseq2/pak0.pak`) for that.

Also:

- sounds and music: CC0 `.ogg`, one mixer for SDL2, AAudio and AVAudioEngine ([credits](sys/android/app/src/main/assets/sounds/LICENSE.md))
- English, Russian, European Portuguese and Spanish (Spain) UI
- `realms-pascal`, a Free Pascal program running the sandbox, and `realms-launcher`
- an experimental presence relay (`server/`) that shows other players
- a cosmetics shop paid with in-game coins

## Platforms

| Platform | Code | Stack | CI |
| :--- | :--- | :--- | :--- |
| Linux | `sys/desktop/` | SDL2, OpenGL 3.3 (1.x fallback), `.deb` | [desktop-debian](.github/workflows/desktop-debian.yml) |
| macOS | `sys/desktop/` | SDL2, OpenGL 3.3 (1.x fallback), `.app` | [desktop-macos](.github/workflows/desktop-macos.yml) |
| Windows 10/11 (x64, ARM64) | `sys/desktop/` | SDL2, OpenGL 3.3 (1.x fallback), `.zip` | [desktop-windows](.github/workflows/desktop-windows.yml) |
| Windows XP SP3, Vista and later (x86, 32-bit) | `sys/desktop/` | SDL2, OpenGL 3.3 (1.x fallback), `.zip`, cross-built in a Linux container | [desktop-windows](.github/workflows/desktop-windows.yml) |
| Windows 95, 98, ME | `sys/desktop/`, `sys/win98/` | own Win32 layer or SDL 1.2, OpenGL 1.x, `.zip`, cross-built in a Linux container | [desktop-windows](.github/workflows/desktop-windows.yml) |
| Handhelds (aarch64 Linux) | `sys/desktop/`, `sys/portmaster/` | SDL2, OpenGL ES 3.0, PortMaster | [handheld-portmaster](.github/workflows/handheld-portmaster.yml) |
| Android | `sys/android/` | GameActivity, OpenGL ES 3.0 | [android-sandbox](.github/workflows/android-sandbox.yml) |
| iOS | `sys/ios/` | UIKit, Metal | [ios-sandbox](.github/workflows/ios-sandbox.yml) |
| Relay | `server/` | Python 3.10+ | [network-foundation](.github/workflows/network-foundation.yml) |

## Download

[Releases](https://github.com/kaytestudio/ekron-realms/releases) have a `.deb`, a macOS app, an Android debug APK and an unsigned iOS IPA. Windows x64, ARM64 and 32-bit (XP and later) zips and a PortMaster zip are added from the release after 1.0.0, and a Windows 95/98/ME zip ([docs/WINDOWS98.md](docs/WINDOWS98.md)). None of them are signed with a store or developer certificate:

- macOS: unzip, then right-click `EkronRealms.app` and choose **Open** (or `xattr -dr com.apple.quarantine EkronRealms.app`).
- Windows: unzip anywhere and run `ekron-realms.exe`. If SmartScreen warns, choose **More info**, then **Run anyway**.

## Building

Linux:

```bash
sudo apt-get install -y build-essential cmake ninja-build libsdl2-dev libgl1-mesa-dev libssl-dev fpc
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/ekron-realms
```

macOS:

```bash
brew install cmake ninja sdl2 fpc
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
open build/EkronRealms.app
```

Free Pascal (`fpc`) is optional. Without it you get the C++ client only, and Quake 2 maps open without the game running in them.

Windows, handhelds, Android, iOS, packaging and the Free Pascal options are in [BUILD.md](BUILD.md). Controls, console commands and multiplayer are in [docs/CONTROLS.md](docs/CONTROLS.md).

## Tests

```bash
ctest --test-dir build --output-on-failure
python3 tools/validate_i18n.py
python3 tools/validate_ios_shaders.py
python3 tools/validate_android_shaders.py && python3 tools/validate_desktop_shaders.py   # need glslangValidator
python3 -m unittest discover -s tests/network
```

CI also runs the Realms tests on an Android emulator and with the static iOS libraries on macOS.

## Layout

- `realms/`: Realms engine (C ABI, C++ side, Pascal core)
- `game/`: Quake 2 game module (Free Pascal)
- `sys/desktop`, `sys/android`, `sys/ios`: platform clients
- `sys/portmaster/`: PortMaster port files for handhelds
- `server/`: presence relay
- `Projects/`: Free Pascal programs and Lazarus projects
- `tests/`, `tools/`, `docs/`

The platform READMEs under `sys/` are in Russian.

## License

AGPL-3.0, see [LICENSE](LICENSE). Vendored `stb_image`, `stb_vorbis` and `tinygltf` keep their own licenses. See [CONTRIBUTING.md](CONTRIBUTING.md).
