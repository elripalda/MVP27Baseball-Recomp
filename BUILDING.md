# Building MVP 27 College Baseball

The game's program is not in this repository. The recompiler reads it from your own disc and writes it as C++ on your PC. The rest is the runtime that stands in for the PlayStation 2, and our own menus, broadcast graphics and settings.

You need CMake 3.16 or newer, Ninja, Python 3, a C++17 compiler (GCC or Clang), SDL2, and your MVP 07 NCAA Baseball disc image (USA, SLUS-21582).

```
python3 tools/extract_iso.py "MVP 07 NCAA Baseball (USA).iso"
cmake -G Ninja -S . -B out
ninja -C out
```

The first command puts the disc's program into `game/`. The second one makes `generated/` from it. The third takes a while the first time: about 35,000 functions are compiled.

For Windows, build with MinGW-w64: add `--toolchain mingw.cmake` to the `cmake` line and put `SDL2.dll` next to the program.

Start `out/mvp07` and choose your disc image. Without the release's `mods` folder it plays MVP 07 as it was, with our settings.

For Android, see [android/BUILDING.md](android/BUILDING.md).

## What Is Not in Here

| Left out | Why |
| --- | --- |
| `game/`, `generated/` | They are the game, or made from it. Yours come from your own disc. |
| `mods/mvp27.pack` | College Baseball 27 is @ElChibo's work. It comes with the release. |
| `mods/espn` | Menu art, school and conference logos, makers' marks, uniforms, network graphics and music belong to their owners. It comes with the release. |
| The tools that make that art | They work on files that can't be in here. |
| Songs | Bring your own. |
| `generated/modfn_*` | The functions College Baseball 27 changes, compiled ahead. Without them they are interpreted, a little slower. `tools/recomp/mod_native.py` makes them from the mod's program. |
| `generated/vu1_blocks*` | Faster versions of the graphics code, recorded while playing. The game runs without them, a little slower. `--vu1-gen` makes them. |

## Making a Release

`tools/release/make_release.py` explains the steps. It compares everything that goes into the zip with the original disc, with the disc's archives opened, and refuses when a connected piece of 512 bytes or more of a game file is in there. The one exception is `MVP27.exe`: it is made from the game's program and may hold up to 2 KB of it as it was.

## Tests

```
g++ -std=c++17 -Iruntime/src runtime/tests/events_test.cpp runtime/src/game_events.cpp -o events_test && ./events_test
g++ -std=c++17 -Iruntime/src runtime/tests/backup_test.cpp runtime/src/save_backup.cpp -o backup_test -lpthread && ./backup_test
```
