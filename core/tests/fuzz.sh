#!/bin/sh
# Build the game for the PC with sanitizers. usage: fuzz.sh OUTPUT_PROGRAM
set -e
cd "$(dirname "$0")/.."
# With REFERENCE=DIR: the engine in DIR/oe1 as it came (first commit), for "frames".
if [ -n "$REFERENCE" ]; then
	F="-g -O1 -fwrapv -funsigned-char -fno-strict-aliasing -w -DGAME_OE1=1 -DOE_STANDALONE_BRIDGE
		-I$REFERENCE -I$REFERENCE/oe1 -idirafter src/port $FUZZ_CFLAGS"
	${HOSTCC:-cc} $F -DOE_N64 -c src/engine/oe1/stubs.c -o "$1.stubs.o" # no lighting options
	${HOSTCC:-cc} $F $(ls "$REFERENCE"/oe1/*.c | grep -v stubs.c) "$REFERENCE"/*.c tests/fuzz_game.c \
		"$1.stubs.o" -o "$1" -lz -lm
	rm -f "$1.stubs.o"
	exit
fi
${HOSTCC:-cc} -g -O1 -fno-omit-frame-pointer -fwrapv -funsigned-char -fno-strict-aliasing -w \
	-fsanitize=address,undefined -fno-sanitize=shift,pointer-overflow $FUZZ_CFLAGS \
	-DGAME_OE1=1 -DOE_N64 -DOE_STANDALONE_BRIDGE \
	-Isrc/port -Isrc/engine -Isrc/engine/oe1 -Isrc/third_party \
	src/engine/oe1/*.c src/engine/moddata.c src/port/n64_bar.c src/port/n64_files.c \
	src/port/n64_res.c tests/fuzz_game.c -o "$1" -lm
