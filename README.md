# Orcs & Elves N64 Port

A Nintendo 64 (libdragon) port of **Orcs & Elves** (BREW, 2006), based on the
engine in [sweetpalma/orcs-and-elves-vita](https://github.com/sweetpalma/orcs-and-elves-vita).

**No game data is included.** You supply your own copy of the BREW release.

## Status: playable prototype

Tested in ares with the real game data, using scripted and random input:

- Menus, story, dialogs, combat, shop, cutscenes, automap and death all work.
- All nine maps (6000 to 6008) load and run.
- Saving and loading work, also after restarting the emulator.
- In ares, the game runs at about 24 to 31 frames per second in most scenes.
  The last map is the slowest, at about 12 to 17.

Not done yet: a full playthrough, a listening check of the sound, and a test on
a real console or flashcart.

The Vita port's remastered lighting is left out: it needs about 19 MB of RAM.
Orcs & Elves II is not included yet.

## What you need

- An Expansion Pak (8 MB), and a cartridge or emulator with 32 KB SRAM saves.
- An overclocked console is fine: the game finds out and keeps its normal speed.
- **Python 3.8+**.
- **Your own copy of the game**, the BREW release. It must contain:

| File | Bytes | CRC32 |
|---|---:|---|
| `orcsandelves.bar` | 2099797 | `063544a5` |
| `orcsandelves.mod` | 198280 | `ac062b45` |

## How to build the ROM

1. Download `N64OrcsAndElvesPort-<version>.zip` from
   [Releases](https://github.com/BigChat88/N64OrcsAndElvesPort/releases) and unzip it.
   It has the compiled engine and the Windows tools.
2. Put your game zip (or the two files) in `input/`.
3. Run the builder:
   - **Windows:** double-click `build.cmd`.
   - **Linux / macOS:** run `app/vendor/bin/build-tools.sh` once, then
     `python3 app/build_rom.py`.
4. Your ROM is `output/oe1.z64`.

**Do not share that ROM:** it contains the game.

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

**Options → Frame Rate** chooses between a steady 30 FPS (25 on PAL televisions)
and `Max`, as fast as the console can.

A or Start also skips the libdragon animation at power-on.

## Layout

- `app/`: the ROM builder. See [app/README.md](app/README.md).
- `core/`: the engine and the N64 code. See [core/README.md](core/README.md).
- `input/`, `output/`: your game goes in, your ROM comes out. Git ignores both.
- `VERSION`: the version number of the next release.

## Releases

Every push to `main` runs `.github/workflows/release.yml`: it builds the engine
and the Windows tools, and publishes them as release `v<VERSION>`. Change
`VERSION` to start a new release; without a change, the push updates the
current one. No game data is involved.

## License

GPL-3.0, like the upstream project. See `LICENSE` and `NOTICE`.
