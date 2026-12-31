/* What the other ports of this engine define in their host layer. */
#include "game.h"

/* The game moves in steps of 40 ms, 25 a second: there is nothing to lock, only
 * an even pace to keep. */
int N64_frameLock = 1;
int N64_lockedFps = 25;
