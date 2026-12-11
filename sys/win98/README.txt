Ekron Realms @PROJECT_VERSION@ for Windows 95, 98 and ME

Two programs, the same game:

  ekron-realms.exe      Windows' own window, input and sound (WGL, waveOut,
                        joyGetPosEx). No DLL needed. Try this one first.
  ekron-realms-sdl.exe  The same on SDL 1.2 (SDL.dll, next to it). Try it
                        when ekron-realms.exe has no picture or no sound.

Both need an OpenGL driver for the graphics card (OpenGL 1.1 or later;
Windows 98's own software OpenGL works but is slow). The game uses the
OpenGL 1.x renderer on 98, at 16-bit or 32-bit colour.

The log of each run goes to ekron-realms.log in this folder. Started from
an MS-DOS Prompt as "ekron-realms > out.txt", it goes to out.txt instead.

Quake 2 maps: copy Quake 2's baseq2 folder (with pak0.pak) into the assets
folder here, or start the game with --quake2 C:\QUAKE2

Settings are kept in Application Data\KayteStudio\EkronRealms in the
Windows folder (or a user folder next to the program on the first
Windows 95).

When something doesn't work, send ekron-realms.log, and the message if
Windows says that a file or a "procedure entry point" is missing.

https://github.com/kaytestudio/ekron-realms
