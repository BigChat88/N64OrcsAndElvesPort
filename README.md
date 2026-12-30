# Orcs & Elves N64 Port

A Nintendo 64 (libdragon) port of **Orcs & Elves** (BREW, 2006), based on the
engine in [sweetpalma/orcs-and-elves-vita](https://github.com/sweetpalma/orcs-and-elves-vita).

**No game data is included.** You supply your own copy of the BREW release.

## Status: playable prototype

Tested in ares with the real game data, using scripted and random input:

- Menus, story, dialogs, combat, shop, cutscenes, automap and death all work.
- All nine maps (6000 to 6008) load and run.
- Saving and loading work, also after restarting the emulator.
- Drawing the 3D view takes 20 to 86 ms depending on the scene.

Not done yet: a full playthrough, a listening check of the sound, and a test on
a real console or flashcart.

The Vita port's remastered lighting is left out: it needs about 19 MB of RAM.
Orcs & Elves II is not included yet.

## Requirements

- Expansion Pak (8 MB).
- A cartridge or emulator with 32 KB SRAM saves. The ROM header asks for it.
- To build: [libdragon](https://github.com/n64brew/libdragon), `preview` branch,
  with `N64_INST` set; Python 3; a C compiler for the PC.

## Building

Put these two files in `data/`:

| File | Bytes | CRC32 |
|---|---:|---|
| `orcsandelves.bar` | 2099797 | `063544a5` |
| `orcsandelves.mod` | 198280 | `ac062b45` |

```sh
make            # oe1.z64
make test       # tests on the PC
make SCRIPT=file BUILD_DIR=build-script   # scripted test build, see src/port/main.c
make selftest   # selftest.z64: tests the port on a console, no game data needed
```

The build checks the files and decodes the QCELP sounds on the PC. Without them
the ROM still builds, but it only shows a notice.

**Do not share a ROM built with your game files:** it contains the game.

## Controls

| Button | In the game | In menus |
|---|---|---|
| D-Pad / stick | Move and turn | Navigate |
| A, Z | Attack, talk, use | Select |
| B | Map | Back |
| C-Left, C-Right | Strafe | Left, right |
| C-Down | Pass turn | Down |
| C-Up | Quick potion menu | Up |
| L, R | Previous, next weapon | |
| Start | Menu | |

## Layout

- `src/engine/`: the upstream engine. The first commit is an unmodified copy, so
  `git diff` against it shows every change. N64 changes are under `OE_N64`.
- `src/port/`: the console side (display, controller, sound, saves, ROM archive).
- `tools/`: PC tools used by the build.
- `tests/`: PC tests and the self-test ROM.

## License

GPL-3.0, like the upstream project. See `LICENSE` and `NOTICE`.
