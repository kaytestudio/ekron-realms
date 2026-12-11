# Ekron Realms

A first-person city sandbox. You walk around an abandoned street, build with walls, furniture and props, carry things around with a gravity gun, drive a UAZ-469 and fly an FPV drone.

It runs on Linux, macOS, Windows (10/11, 32-bit XP and Vista, even 95/98/ME), Android, iOS and aarch64 handhelds like the Anbernic RG40XXH, all from the same C++17 code. Desktop builds use SDL2 and OpenGL, Android uses OpenGL ES 3 and iOS uses Metal.

Underneath is [Realms](realms/README.md), Quake 2's `qcommon` as a Free Pascal library with a C ABI (there's a C++ fallback). It loads Quake 2 maps and runs the Pascal port of the Quake 2 game code in `game/`, so deathmatch, coop, demos and the usual console settings work. You need your own `baseq2/pak0.pak` for that.

The UI is in English, Russian, Portuguese and Spanish, and the sounds and music are CC0 ([credits](sys/android/app/src/main/assets/sounds/LICENSE.md)). There's also a cosmetics shop that only takes in-game coins, and an experimental relay in `server/` that shows other players.

## Download

Get it from [releases](https://github.com/kaytestudio/ekron-realms/releases): a `.deb`, a macOS app, an Android debug APK and an unsigned iOS IPA. From 1.0.1 there are also Windows zips (x64, ARM64, 32-bit, 95/98/ME, see [docs/WINDOWS98.md](docs/WINDOWS98.md)) and a PortMaster zip.

Nothing is signed. On macOS, right-click `EkronRealms.app` and pick Open. On Windows, if SmartScreen complains, click More info, then Run anyway.

## Building

On Linux:

```bash
sudo apt-get install -y build-essential cmake ninja-build libsdl2-dev libgl1-mesa-dev libssl-dev fpc
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/ekron-realms
```

macOS is the same after `brew install cmake ninja sdl2 fpc`, and you get `build/EkronRealms.app`. `fpc` is optional: without it you only get the C++ client, and Quake 2 maps load without the game code.

Windows, the handhelds, Android, iOS, packaging and tests are in [BUILD.md](BUILD.md). Controls, console commands and multiplayer are in [docs/CONTROLS.md](docs/CONTROLS.md).

## Layout

`realms/` is the engine, `game/` the Quake 2 game module, `sys/` the platform clients (their READMEs are in Russian), `server/` the relay, and `Projects/` the Free Pascal programs (`realms-pascal`, `realms-launcher`) and Lazarus projects.

## License

AGPL-3.0, see [LICENSE](LICENSE). The vendored `stb_image`, `stb_vorbis` and `tinygltf` keep their own licenses. If you want to contribute, read [CONTRIBUTING.md](CONTRIBUTING.md).
