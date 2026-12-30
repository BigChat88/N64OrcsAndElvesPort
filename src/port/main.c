/* Console host loop: plays the BREW shell around the applet (keys, repeat and
 * the 15 ms timer), like the upstream PC and Vita loops. */
#include <libdragon.h>

#include "game.h"
#include "n64_port.h"
#include "n64_save.h"

#define TICK_MS 15
#define KEY_REPEAT_START 320
#define KEY_REPEAT_RATE 80
#define KB_AUTOREPEAT 0x40
#define MAX_CATCH_UP 4 /* ticks per drawn frame when drawing is slow */

int main(void)
{
	PlatKeyEvent ev[16];
	uint32_t nextTick, nextRepeat = 0;
	int heldKey = 0, r;
	Applet *app;

	debug_init_isviewer();
	debug_init_usblog();
	joypad_init();

	if (get_memory_size() < 8 * 1024 * 1024)
		N64_fatal("EXPANSION PAK REQUIRED", "This game needs 8 MB of memory.");
	if (dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS)
		N64_fatal("BAD ROM", "The ROM file system is missing.");
	r = Brew_init("rom:", SCREEN_W, SCREEN_H);
	if (r == -1 || r == -2)
		N64_fatal("GAME DATA NOT FOUND",
		          "This ROM was built without the\ngame files.\n\n"
		          "Put your orcsandelves.bar and\norcsandelves.mod in data/ and run\nmake again. See README.md.");
	if (r != 0)
		N64_fatal("STARTUP FAILED", "Out of memory.");
	Save_init();
	Plat_init(SCREEN_W, SCREEN_H, "");
	Audio_init();
	app = App_create(SCREEN_W, SCREEN_H);
	if (!app)
		N64_fatal("STARTUP FAILED", "Out of memory or damaged data.");
	Applet_HandleEvent(app, EVT_APP_START, 0, 0);

	nextTick = Plat_uptimeMs();
	for (;;) {
		uint32_t now;
		int n;
		Plat_pollEvents(ev, 16, &n);
		for (int i = 0; i < n; i++) {
			if (ev[i].down) {
				Applet_HandleEvent(app, EVT_KEY, ev[i].avk, 0);
				heldKey = ev[i].avk;
				nextRepeat = Plat_uptimeMs() + KEY_REPEAT_START;
			} else {
				if (ev[i].avk == heldKey)
					heldKey = 0;
				Applet_HandleEvent(app, EVT_KEY_RELEASE, ev[i].avk, 0);
			}
		}
		now = Plat_uptimeMs();
		if (heldKey && (int32_t)(now - nextRepeat) >= 0) {
			Applet_HandleEvent(app, EVT_KEY, heldKey, KB_AUTOREPEAT);
			nextRepeat = now + KEY_REPEAT_RATE;
		}
		if (Brew_quitRequested()) /* "Exit" in the menu: nowhere to go but the start */
			N64_fatal("ORCS & ELVES", "You can turn off the console.\n\nPress RESET to play again.");
		for (int left = MAX_CATCH_UP; left > 0 && (int32_t)(now - nextTick) >= 0; left--) {
			nextTick += TICK_MS;
			N64_setSkipPresent(left > 1 && (int32_t)(now - nextTick) >= 0);
			Applet_Tick(app);
		}
		N64_setSkipPresent(0);
		if ((int32_t)(now - nextTick) >= 0) /* too far behind (map load): do not chase it */
			nextTick = now;
		N64_audioPump();
	}
}
