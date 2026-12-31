#!/bin/sh
# Build a game for the PC with sanitizers. usage: [GAME=oe2] fuzz.sh OUTPUT_PROGRAM
set -e
GAME=${GAME:-oe1}
DEF=-DGAME_$(echo "$GAME" | tr a-z A-Z)=1
cd "$(dirname "$0")/.."
# With REFERENCE=DIR: the engine in DIR/$GAME as it came (first commit), for "frames".
if [ -n "$REFERENCE" ]; then
	F="-g -O1 -fwrapv -funsigned-char -fno-strict-aliasing -w $DEF -DOE_STANDALONE_BRIDGE
		-I$REFERENCE -I$REFERENCE/$GAME -idirafter src/port $FUZZ_CFLAGS"
	STUBS=; [ "$GAME" = oe1 ] && STUBS="$1.stubs.o" &&
		${HOSTCC:-cc} $F -DOE_N64 -c src/engine/oe1/stubs.c -o "$STUBS" # no lighting options
	${HOSTCC:-cc} $F $(ls "$REFERENCE"/$GAME/*.c | grep -v stubs.c) "$REFERENCE"/*.c tests/fuzz_game.c \
		$STUBS -o "$1" -lz -lm
	rm -f "$1.stubs.o"
	exit
fi
${HOSTCC:-cc} -g -O1 -fno-omit-frame-pointer -fwrapv -funsigned-char -fno-strict-aliasing -w \
	-fsanitize=address,undefined -fno-sanitize=shift,pointer-overflow $FUZZ_CFLAGS \
	$DEF -DOE_N64 -DOE_STANDALONE_BRIDGE \
	-Isrc/port -Isrc/engine -Isrc/engine/$GAME -Isrc/third_party \
	src/engine/$GAME/*.c src/engine/moddata.c src/port/n64_bar.c src/port/n64_files.c \
	src/port/n64_res.c tests/fuzz_game.c -o "$1" -lm
