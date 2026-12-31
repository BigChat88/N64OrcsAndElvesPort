/* What both engines call on the console (included by their game.h). */
#ifndef N64_ENGINE_H
#define N64_ENGINE_H
#include <stdint.h>

#include "n64_perf.h"

uint16_t *N64_beginView(uint16_t *fb, int bytes);
uint16_t *N64_endView(uint16_t *fb);
void N64_flushCache(void); /* write back and forget everything in the data cache */
uint16_t *N64_uncachedView(uint16_t *fb); /* only while none of it can be in the cache */
/* Height of the black bars about to be drawn over the view (0: none). */
extern int N64_letterbox;
/* 1 when the next present is the last thing the tick does, so that the copy to
 * the screen may go on in the background. */
extern int N64_presentLater;
extern int N64_frameLock; /* show a picture every second field at most (Options) */
extern int N64_lockedFps;

/* no remastered lighting: compile the hooks of the other ports away */
#define BrewLight_begin(...) ((void)0)
#define BrewLight_floor(...) ((void)0)
#define BrewLight_span(...) ((void)0)
#define BrewLight_weapon(...) ((void)0)
#define BrewLight_tagCaster(...) ((void)0)
#define BrewLight_poseCaster(...) ((void)0)
#define BrewView_begin(...) ((void)0)
#define BrewView_line(...) ((void)0)
#define BrewView_sprite(...) ((void)0)
#define BrewView_effect(...) ((void)0)
#endif
