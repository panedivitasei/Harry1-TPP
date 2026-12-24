# Harry1-TPP

The definitive third-person perspective mod for LEGO Harry Potter: Years 1-4.

## Compatibility
This mod is only compatible with the below Steam version of the game.
| Executable | File version | Steam build |
|---|---|---|
| harry1.exe | 1.0.0.0 | 23239106 |

## Features

- Third-person camera 
- Mouse support
- Freecam (F3) 
- Split-screen support
- Skippable cutscenes
- Sensitivity settings in options
- And much more!

Most features can be configured via `LegoHarry1.ini`.

## Install

Copy `dinput8.dll` and `LegoHarry1.ini` from the release into the `Years 1-4` game folder (`steamapps\common\LHPCR\Years 1-4`).

## Build

Requires 64-bit MSVC and CMake 3.20 or newer.

```
cmake -S . -B build -A x64
cmake --build build --config Release
```
