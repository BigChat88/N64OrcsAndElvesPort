#!/usr/bin/env python3
"""Check the user's Orcs & Elves BREW files and lay out the ROM file system.

usage: prepare_data.py DATA_DIR FILESYSTEM_DIR BUILD_DIR
"""
import gzip
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

EXPECTED = {
    "orcsandelves.bar": (2099797, 0x063544A5),
    "orcsandelves.mod": (198280, 0xAC062B45),
}


def data_resources(bar):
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


def main():
    data, fs, build = map(Path, sys.argv[1:4])
    present = [n for n in EXPECTED if (data / n).is_file()]
    for name in EXPECTED:
        (fs / name).unlink(missing_ok=True)
    shutil.rmtree(fs / "snd", ignore_errors=True)
    wavs = build / "wav"
    shutil.rmtree(wavs, ignore_errors=True)
    wavs.mkdir(parents=True)
    (fs / "about.txt").write_text("Orcs & Elves N64 port\n")
    if not present:
        print("note: no game files in data/ -- the ROM will only show a notice")
        return
    for name, (size, crc) in EXPECTED.items():
        path = data / name
        if not path.is_file():
            sys.exit(f"error: {path} is missing")
        blob = path.read_bytes()
        if len(blob) != size or zlib.crc32(blob) != crc:
            sys.exit(f"error: {path} is not the supported BREW release "
                     f"(want {size} bytes, CRC32 {crc:08x}; got {len(blob)}, {zlib.crc32(blob):08x})")
        shutil.copyfile(path, fs / name)
    count = 0
    tmp = build / "sound.pmd"
    for rid, blob in data_resources((data / "orcsandelves.bar").read_bytes()):
        if blob[:4] != b"cmid":
            continue
        tmp.write_bytes(blob)
        code = subprocess.run([str(build / "pmd2wav"), str(tmp), str(wavs / f"{rid}.wav")]).returncode
        if code == 0:
            count += 1
        else:
            print(f"warning: sound {rid} could not be decoded")
    print(f"{count} sounds decoded")


if __name__ == "__main__":
    main()
