# core: the engine and the N64 code

- `src/engine/`: the upstream engine. The first commit of the repository is an
  unmodified copy, so a diff against it shows every change. N64 changes are
  under `OE_N64`.
- `src/port/`: the console side (display, controller, sound, saves, ROM archive).
- `tools/pmd2wav.c`: PC tool that decodes the game's QCELP sounds.
- `tests/`: PC tests and the self-test ROM.
- `libdragon/`: the N64 SDK, as a submodule pinned to a known revision.

With libdragon installed and `N64_INST` set:

```sh
git submodule update --init
make engine      # build/oe1.elf.stripped + .sym, for app/build_rom.py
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
