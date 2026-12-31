# core: the engine and the N64 code

- `src/engine/`: the upstream engines, `oe1` and `oe2`. The first commit of the
  repository has an unmodified copy of `oe1` and commit 033ea01 one of `oe2`, so a
  diff against them shows every change. N64 changes are under `OE_N64`. The drawing
  code that both games share is in `n64_view.h`, `n64_columns.h`, `n64_flats.h` and
  `n64_gaps.h`.
- `src/port/`: the console side (display, controller, sound, saves, ROM archive).
- `tools/pmd2wav.c`: PC tool that decodes the game's QCELP sounds.
- `tests/`: PC tests and the self-test ROM.
- `libdragon/`: the N64 SDK, as a submodule pinned to a known revision.

With libdragon installed and `N64_INST` set:

```sh
git submodule update --init
make engine      # build/oe1.elf.stripped + .sym, for app/build_rom.py
make engine GAME=oe2   # the second game, in build_oe2/
make test        # tests on the PC
make selftest    # selftest.z64: tests the port on a console, no game needed
```

Scripted test build (commands in `src/port/main.c`):

```sh
make engine SCRIPT=1 BUILD_DIR=build_script
python3 ../app/build_rom.py --engine-dir build_script --script keys.txt
```

In a script, `perf` logs the time spent in each phase of the frame, and `verify`
redraws every view in the original order and counts the ones whose pixels differ.

`tests/fuzz.sh` builds the whole game for the PC, with the memory checkers of
gcc, and presses random keys through every level (it needs the game's files):

```sh
sh tests/fuzz.sh /tmp/fuzz && /tmp/fuzz GAME_DIR SEED SECONDS_PER_MAP
```

`GAME=oe2` builds the second game. The same program can print a checksum of every frame to compare the N64 code with
the original engine; see the comments in `tests/fuzz.sh` and `tests/fuzz_game.c`.
Compare a big-endian build: the fast paths assume one.

With `views` as a fourth argument (`fuzz GAME_DIR SEED 1 views`) it draws every
level from every open tile in eight directions instead: compare that after any
change to the renderer.

For speed, a script (`SCRIPT=1`, see `src/port/main.c`) can call `bench`, which
times those views on the console and lists the slowest. The functions marked
`HOT_CODE` have to fit in the 16 KB instruction cache together
(`mips64-elf-size -A build/src/engine/oe1/render.o`, section `.text.oe_hot`).
