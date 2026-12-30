#!/usr/bin/env python3
"""
build_rom.py -- turn an original Orcs & Elves BREW game into a Nintendo 64 ROM.

    python build_rom.py                         # input/ -> output/oe1.z64
    python build_rom.py --game X.zip --out Y.z64

Pipeline:
    1. check orcsandelves.bar / orcsandelves.mod (size and CRC32)
    2. pmd2wav        QCELP sound resources  -> <id>.wav
    3. audioconv64    <id>.wav               -> snd/<id>.wav64
    4. mkdfs          file tree              -> oe1.dfs
    5. n64tool        elf + sym + dfs        -> oe1.z64
       ed64romconfig  stamps the save type

It never compiles anything: see app/README.md for where the engine and the
host tools come from. Standard library only.
"""
from __future__ import annotations

import argparse
import gzip
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
CORE = ROOT / "core"
TOOL_NAMES = ("pmd2wav", "audioconv64", "mkdfs", "n64tool", "ed64romconfig")

# The one supported release (BREW 7.0.41): size, CRC32.
GAME_FILES = {
    "orcsandelves.bar": (2099797, 0x063544A5),
    "orcsandelves.mod": (198280, 0xAC062B45),
}


def log(msg: str) -> None:
    print(msg, flush=True)


def die(msg: str):
    print(f"error: {msg}", file=sys.stderr)
    sys.exit(1)


def project_version() -> str:
    try:
        return (ROOT / "VERSION").read_text(encoding="utf-8").strip() or "0.0.0"
    except OSError:
        return "0.0.0"


def run(cmd: list, **kw) -> None:
    cmd = [str(c) for c in cmd]
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, errors="replace", **kw)
    if p.returncode != 0:
        die(f"{Path(cmd[0]).name} failed (exit {p.returncode})\n{p.stdout}")


def find_tool(name: str, extra_dir: Path | None) -> Path:
    exe = name + (".exe" if os.name == "nt" else "")
    dirs = [extra_dir] if extra_dir else []
    if os.environ.get("N64_INST"):
        dirs.append(Path(os.environ["N64_INST"]) / "bin")
    dirs.append(HERE / "vendor" / "bin")
    for d in dirs:
        if (d / exe).is_file():
            return d / exe
    which = shutil.which(name)
    if which:
        return Path(which)
    die(f"host tool '{name}' not found.\n"
        f"  Windows: download the release zip, which includes it.\n"
        f"  Linux/macOS: run app/vendor/bin/build-tools.sh")


def find_engine(engine_dir: Path | None) -> tuple[Path, Path]:
    dirs = [engine_dir] if engine_dir else [HERE / "vendor" / "engine", CORE / "build"]
    for d in dirs:
        elf, sym = d / "oe1.elf.stripped", d / "oe1.elf.sym"
        if elf.is_file() and sym.is_file():
            return elf, sym
    die("compiled engine not found (oe1.elf.stripped + oe1.elf.sym).\n"
        "  Download the release zip, which includes it, or run `make engine` in core/.")


# ------------------------------------------------------------------- game files
def candidates(path: Path):
    """Yield (name, bytes) of possible game files in a zip, a folder or a file."""
    if path.is_dir():
        for p in sorted(path.iterdir()):
            if p.suffix.lower() in (".zip", ".bar", ".mod"):
                yield from candidates(p)
    elif zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                base = info.filename.replace("\\", "/").rsplit("/", 1)[-1]
                # skips the "._name" companions macOS adds to zips
                if base.lower().endswith((".bar", ".mod")) and not base.startswith("."):
                    yield base, z.read(info)
    else:
        yield path.name, path.read_bytes()


def load_game(path: Path) -> dict[str, bytes]:
    found: dict[str, bytes] = {}
    seen = []
    for name, blob in candidates(path):
        crc = zlib.crc32(blob)
        seen.append(f"    {name}: {len(blob)} bytes, CRC32 {crc:08x}")
        for want, sig in GAME_FILES.items():
            if (len(blob), crc) == sig:
                found[want] = blob
    missing = [n for n in GAME_FILES if n not in found]
    if missing:
        want = "\n".join(f"    {n}: {GAME_FILES[n][0]} bytes, CRC32 {GAME_FILES[n][1]:08x}"
                         for n in missing)
        die(f"game files not found in {path}\n  needed:\n{want}\n  found:\n"
            + ("\n".join(seen) or "    (nothing)"))
    return found


def data_resources(bar: bytes):
    """Yield (id, payload) for every data resource (type 6) of a BREW .bar."""
    ntypes, = struct.unpack_from("<H", bar, 6)
    typedir, = struct.unpack_from("<I", bar, 0x08)
    table, = struct.unpack_from("<I", bar, 0x10)
    end, = struct.unpack_from("<I", bar, 0x18)
    offsets = [*struct.unpack_from(f"<{(end - table) // 4}I", bar, table), len(bar)]
    for k in range(ntypes):
        rtype, first, span, index = struct.unpack_from("<4H", bar, typedir + 8 * k)
        if rtype != 6:
            continue
        for j in range(span + 1):
            if index + j + 1 >= len(offsets):
                break
            raw = bar[offsets[index + j]:offsets[index + j + 1]]
            if len(raw) < 2:
                continue
            data = raw[struct.unpack_from("<H", raw)[0]:]
            yield first + j, gzip.decompress(data) if data[:2] == b"\x1f\x8b" else data


def build_sounds(bar: bytes, tools: dict[str, Path], work: Path, out: Path) -> int:
    wavs = work / "wav"
    wavs.mkdir()
    out.mkdir()
    n = 0
    for rid, blob in data_resources(bar):
        if blob[:4] != b"cmid":
            continue
        pmd = work / f"{rid}.pmd"
        pmd.write_bytes(blob)
        run([tools["pmd2wav"], pmd, wavs / f"{rid}.wav"])
        # audioconv64 splits names on '/' only, so on Windows it must run in the
        # input folder and get a bare file name.
        run([tools["audioconv64"], "--wav-compress", "1", "-o", out.resolve(), f"{rid}.wav"],
            cwd=str(wavs))
        if not (out / f"{rid}.wav64").is_file():
            die(f"audioconv64 produced no {rid}.wav64")
        n += 1
    return n


# ----------------------------------------------------------------------- packer
def main() -> None:
    ap = argparse.ArgumentParser(
        description="Build an Orcs & Elves N64 ROM from your own BREW game files.")
    ap.add_argument("--version", action="version",
                    version=f"N64OrcsAndElvesPort {project_version()}")
    ap.add_argument("--game", type=Path, default=ROOT / "input",
                    help="zip or folder with orcsandelves.bar and .mod (default: input/)")
    ap.add_argument("--out", type=Path, default=ROOT / "output" / "oe1.z64",
                    help="output ROM (default: output/oe1.z64)")
    ap.add_argument("--title", default="Orcs & Elves", help="ROM title (max 20 chars)")
    ap.add_argument("--savetype", default="sram256k",
                    help="cartridge save type (default: sram256k)")
    ap.add_argument("--engine-dir", type=Path,
                    help="folder with oe1.elf.stripped + oe1.elf.sym "
                         "(default: app/vendor/engine, then core/build)")
    ap.add_argument("--tools-dir", type=Path, help="folder with the host tools")
    ap.add_argument("--no-audio", action="store_true", help="build a silent ROM, fast")
    ap.add_argument("--script", type=Path,
                    help="input script for an engine built with SCRIPT=1 (testing)")
    args = ap.parse_args()

    log(f"N64OrcsAndElvesPort {project_version()}")
    if not args.game.exists():
        die(f"{args.game}: not found")
    elf, sym = find_engine(args.engine_dir)
    tools = {t: find_tool(t, args.tools_dir) for t in TOOL_NAMES}

    with tempfile.TemporaryDirectory(prefix="oe1-pack-") as tmp:
        work = Path(tmp)
        fsroot = work / "fs"
        fsroot.mkdir()

        log("[1/4] checking the game files")
        game = load_game(args.game)
        for name, blob in game.items():
            (fsroot / name).write_bytes(blob)
        intro = HERE / "vendor" / "fs" / "intro"
        if intro.is_dir():  # the libdragon animation; the game does without it
            shutil.copytree(intro, fsroot / "intro", ignore=shutil.ignore_patterns("*.md"))
        if args.script:
            shutil.copyfile(args.script, fsroot / "script.txt")

        if args.no_audio:
            log("[2/4] sounds: skipped (--no-audio)")
        else:
            log("[2/4] converting the sounds")
            n = build_sounds(game["orcsandelves.bar"], tools, work, fsroot / "snd")
            log(f"      {n} sounds")

        log("[3/4] packing the file system")
        dfs = work / "oe1.dfs"
        run([tools["mkdfs"], dfs, fsroot])

        log("[4/4] assembling the ROM")
        args.out.parent.mkdir(parents=True, exist_ok=True)
        run([tools["n64tool"], "--title", args.title[:20], "--toc", "--output", args.out,
             "--align", "256", elf, "--align", "8", sym, "--align", "16", dfs])
        run([tools["ed64romconfig"], "--savetype", args.savetype, args.out])

    log(f"\nOK -> {args.out}  ({args.out.stat().st_size / 1024 / 1024:.1f} MiB)\n"
        "This ROM contains the game: keep it for yourself.")


if __name__ == "__main__":
    main()
