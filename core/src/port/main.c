/* Console host loop: plays the BREW shell around the applet (keys, repeat and
 * the 15 ms timer), like the upstream PC and Vita loops. */
#include <libdragon.h>
#include <stdio.h>

#include "game.h"
#include "n64_port.h"
#include "n64_save.h"

#define TICK_MS 15
#define KEY_REPEAT_START 320
#define KEY_REPEAT_RATE 80
#define KB_AUTOREPEAT 0x40
#define MAX_CATCH_UP 4 /* ticks per drawn frame when drawing is slow */

#ifdef OE_SCRIPT
/* Test builds (make SCRIPT=1): play "ms key" lines from rom:/script.txt, where
 * key is an AVK code in hex, "map N" loads a map, "sram" re-reads the save,
 * "perf" logs the time per phase, "god" makes the player invulnerable, "shot" pauses for a picture. */
#include <malloc.h>
static void run_script(Applet *app)
{
	static FILE *f;
	static uint32_t due, renders, renderMs, worst, ticks;
	static int have, lastRender;
	static char cmd[32];
	Canvas *cv = app->canvas;
	ticks++;
	if (cv->renderEnd != lastRender) {
		uint32_t d = (uint32_t)(cv->renderEnd - cv->renderStart);
		lastRender = cv->renderEnd;
		renders++;
		renderMs += d;
		if (d > worst)
			worst = d;
	}
	if (!f) {
		f = fopen("rom:/script.txt", "r");
		due = Plat_uptimeMs();
	}
	if (!have) {
		unsigned wait;
		if (!f || fscanf(f, "%u %31[^\n]", &wait, cmd) != 2)
			return;
		due = Plat_uptimeMs() + wait;
		have = 1;
	}
	if ((int32_t)(Plat_uptimeMs() - due) < 0)
		return;
	have = 0;
	if (!strcmp(cmd, "shot")) {
		struct mallinfo mi = mallinfo();
		debugf("SHOT state=%d map=%d pos=%d,%d ang=%d hp=%d renders=%lu avg=%lums worst=%lums flats=%dms heap=%dK ticks=%lu\n",
		       (int)cv->state, (int)cv->mapId, (int)(cv->destX >> 6), (int)(cv->destY >> 6), (int)(cv->destAngle & 0x3ff),
		       (int)app->player->ce.health, renders, renders ? renderMs / renders : 0, worst,
		       (int)(app->render->profFlats - app->render->profStart),
		       (int)(mi.uordblks >> 10), ticks);
		renders = renderMs = worst = 0;
		Perf_report();
		wait_ms(2500);
		Perf_report();
	} else if (!strcmp(cmd, "verify")) {
		extern int N64_verify, N64_verified, N64_differ, N64_fallbacks;
		debugf("VERIFY views=%d differ=%d fallbacks=%d\n", N64_verified, N64_differ, N64_fallbacks);
		N64_verify = 1;
	} else if (!strcmp(cmd, "perf")) {
		debugf("map=%d pos=%d,%d ang=%d ", (int)cv->mapId, (int)(cv->destX >> 6), (int)(cv->destY >> 6),
		       (int)(cv->destAngle & 0x3ff));
		Perf_report();
	} else if (!strcmp(cmd, "god")) {
		app->player->god = 1;
	} else if (!strcmp(cmd, "sram")) {
		Save_init(); /* as if the console had been switched off and on */
		debugf("SRAM Config=%d SaveData=%d\n", IFILEMGR_Test(app->fileMgr, "Config") == SUCCESS,
		       IFILEMGR_Test(app->fileMgr, "SaveData") == SUCCESS);
	} else if (!strncmp(cmd, "map ", 4)) {
		Canvas_loadMap(cv, atoi(cmd + 4), 1);
	} else {
		int k = (int)strtol(cmd, NULL, 16);
		Applet_HandleEvent(app, EVT_KEY, k, 0);
		Applet_HandleEvent(app, EVT_KEY_RELEASE, k, 0);
	}
}
#endif

static void flush_save(Applet *app)
{
	static char failed[] = "SAVE FAILED!";
	if (Save_flush() < 0)
		Hud_addMessage(app->hud, failed, 1); /* in place of "Game Saved" */
}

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
#ifndef OE_SCRIPT
	N64_playIntro();
#endif
	r = Brew_init("rom:", SCREEN_W, SCREEN_H);
	if (r == -1 || r == -2)
		N64_fatal("GAME DATA NOT FOUND",
		          "This ROM was built without the\ngame files.\n\n"
		          "Put your game zip in input/ and\nbuild it with app/build_rom.py.");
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
		N64_finishPresent();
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
		flush_save(app);
		if (Brew_quitRequested()) /* "Exit" in the menu: nowhere to go but the start */
			N64_fatal("ORCS & ELVES", "You can turn off the console.\n\nPress RESET to play again.");
		for (int left = MAX_CATCH_UP; left > 0 && (int32_t)(now - nextTick) >= 0; left--) {
			nextTick += TICK_MS;
			N64_setSkipPresent(left > 1 && (int32_t)(now - nextTick) >= 0);
			N64_finishPresent();
			Applet_Tick(app);
			flush_save(app);
#ifdef OE_SCRIPT
			N64_finishPresent(); /* a command may draw */
			run_script(app);
#endif
		}
		N64_setSkipPresent(0);
		if ((int32_t)(now - nextTick) >= 0) /* too far behind (map load): do not chase it */
			nextTick = now;
		N64_audioPump();
	}
}
