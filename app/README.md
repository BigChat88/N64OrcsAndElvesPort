# app: the ROM builder

`build_rom.py` packs your game files and the compiled engine into `oe1.z64`
(Orcs & Elves) or `oe2.z64` (Orcs & Elves II), or both.
It uses only the Python standard library and compiles nothing.

| Input | Where it looks |
|---|---|
| Game files | `input/`, or `--game` (a zip or a folder) |
| Engine (`oe1.elf.stripped`, `oe1.elf.sym`; `oe2.*`) | `app/vendor/engine/`, then `core/build/` or `core/build_oe2/`, or `--engine-dir` |
| Host tools | `--tools-dir`, `$N64_INST/bin`, `app/vendor/bin/`, then `PATH` |

The release zip already has the engine and the Windows tools. On other systems,
`vendor/bin/build-tools.sh` builds the tools with gcc and g++ from the
`core/libdragon` submodule. They must match the revision of that submodule.

Other options: `--out`, `--title`, `--savetype`, `--no-audio` (fast, silent ROM).
