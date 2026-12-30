#!/bin/sh
# Host tests; also as big-endian MIPS when a cross compiler and qemu are around.
set -e
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
python3 tests/make_bar.py "$T/test.bar"
SRC="tests/test_port.c src/port/n64_bar.c src/port/n64_files.c"
F="-O1 -g -Wall -Wno-unused-function -DOE_N64 -Isrc/port -Isrc/engine -Isrc/engine/oe1 -Isrc/third_party"
${HOSTCC:-cc} $F -fsanitize=address,undefined $SRC -o "$T/host"
"$T/host" "$T/test.bar"
if command -v mips-linux-gnu-gcc >/dev/null && command -v qemu-mips >/dev/null; then
	mips-linux-gnu-gcc $F -static $SRC -o "$T/mips"
	echo "big-endian MIPS:"
	qemu-mips "$T/mips" "$T/test.bar"
fi
