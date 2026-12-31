# Orcs & Elves N64 Port

A Nintendo 64 (libdragon) port of **Orcs & Elves** and **Orcs & Elves II** (BREW),
based on the engines in [sweetpalma/orcs-and-elves-vita](https://github.com/sweetpalma/orcs-and-elves-vita).

**No game data is included.** You supply your own copy of the BREW
releases, of one game or of both. Each game is a ROM of its own.

## Status: playable prototype

Tested in ares with the real game data, using scripted and random input:

| | Orcs & Elves | Orcs & Elves II |
|---|---|---|
| Maps | all nine load and run | all eight load and run |
| Saves | work, also after a restart | work, also after a restart |
| Speed in ares | 24 to 31 frames per second in most scenes, 12 to 17 in the last map | 25 (the most the game does) in most scenes, about 20 in map 6 and less where many monsters or trees meet |
| Picture | same as the original engine's | same as the original engine's |

Orcs & Elves II is newer here and less tested.

Not done yet: a full playthrough, a listening check of the sound, and a test on
a real console or flashcart.

The Vita port's remastered lighting is left out: it needs about 19 MB of RAM.

## What you need

- An Expansion Pak (8 MB), and a cartridge or emulator with 32 KB SRAM saves.
- An overclocked console is fine: the game finds out and keeps its normal speed.
- **Python 3.8+**.
- **Your own copy of a game**, the BREW release. These are the files:

| File | Bytes | CRC32 |
|---|---:|---|
| `orcsandelves.bar` | 2099797 | `063544a5` |
| `orcsandelves.mod` | 198280 | `ac062b45` |
| `orcsandelves2.bar` | 2130702 | `ad370c54` |
| `orcsandelves2.mod` | 292116 | `1631c7f1` |

## How to build the ROM

1. Download `N64OrcsAndElvesPort-<version>.zip` from
   [Releases](https://github.com/BigChat88/N64OrcsAndElvesPort/releases) and unzip it.
   It has the compiled engines and the Windows tools.
2. Put your game zip, or both, in `input/` (or the files themselves).
3. Run the builder:
   - **Windows:** double-click `build.cmd`.
   - **Linux / macOS:** run `app/vendor/bin/build-tools.sh` once, then
     `python3 app/build_rom.py`.
4. Your ROM is `output/oe1.z64`; for the second game, `output/oe2.z64`.

**Do not share those ROMs:** they contain the game.

## Controls

| Button | In the game | In menus |
|---|---|---|
| D-Pad / stick | Move and turn | Navigate |
| A, Z | Attack, talk, use | Select |
| B | Map | Back |
| C-Left, C-Right | Strafe | Left, right |
| C-Down | Pass turn | Down |
| C-Up | Quick potion menu (second game: move) | Up |
| L, R | Previous, next weapon | |
| Start | Menu | |

In the first game, **Options → Frame Rate** chooses between a steady 30 FPS (25 on PAL televisions)
and `Max`, as fast as the console can. The second game moves
25 times a second and has no such option.

A or Start also skips the libdragon animation at power-on.

## Layout

- `app/`: the ROM builder. See [app/README.md](app/README.md).
- `core/`: the engine and the N64 code. See [core/README.md](core/README.md).
- `input/`, `output/`: your game goes in, your ROM comes out. Git ignores both.
- `VERSION`: the version number of the next release.

## Releases

Every push to `main` runs `.github/workflows/release.yml`: it builds the engines
and the Windows tools, and publishes them as release `v<VERSION>`. Change
`VERSION` to start a new release; without a change, the push updates the
current one. No game data is involved.

## License

GPL-3.0, like the upstream project. See `LICENSE` and `NOTICE`.
