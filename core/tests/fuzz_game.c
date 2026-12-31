/* Runs the whole game on the PC, with the console's own resource and save code
 * but no screen or sound, pressing random keys. See fuzz.sh.
 * usage: fuzz_game DATA_DIR SEED SECONDS_OF_GAME_PER_MAP [frames]
 * With "views" instead it draws every level from everywhere (see allViews).
 * With "frames" it never skips one and prints a checksum of each, to compare the
 * engine as it came (built without OE_N64) with the console's. */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"
#include "n64_port.h"
#include "n64_save.h"

static uint32_t clockMs = 1000;
static int skip;
static uint8_t sram[SAVE_SRAM_SIZE];
int N64_letterbox, N64_presentLater;
#ifdef GAME_OE2
enum { TICK = 40, FIRST_MAP = 1, NUM_MAPS = 8, ST_TRAVEL = 11 };
#define HEALTH baseCe.health
#define Canvas_loadMap Canvas_loadMapEx
#else
enum { TICK = 15, FIRST_MAP = 6000, NUM_MAPS = 9, ST_TRAVEL = 12 };
#define HEALTH ce.health
#endif
static unsigned long presents;
static int frames;
static Applet *theApp;

uint16_t *N64_beginView(uint16_t *fb, int bytes) { (void)bytes; return fb; }
uint16_t *N64_endView(uint16_t *fb) { return fb; }
uint16_t *N64_uncachedView(uint16_t *fb) { return fb; }
void N64_flushCache(void) {}
void N64_audioPump(void) {}
void SaveHw_read(uint8_t *b) { memcpy(b, sram, sizeof(sram)); }
int SaveHw_write(const uint8_t *b, int at, int size) { memcpy(sram + at, b, (size_t)size); return 1; }
int OE_shouldSkipPresent(void) { return skip; }
void OE_captureWorld(const int16_t *r)
{
	(void)r;
#if defined(GAME_OE2) && !defined(OE_N64) /* the padlock, left to this hook by the original */
	if (theApp && theApp->canvas->state == 0x13)
		Render_draw2DSprite(theApp->render, 0xd, theApp->canvas->lockCorrectHits, theApp->canvas->screenCenterX - 0x2c,
		                    theApp->canvas->renderRect[1] + 0x14, 0, 0, 0x100, 0);
#endif
}
void OE_captureRenderedWorld(Render *r) { (void)r; }
void OE_invalidateLighting(void) {}
#if defined(GAME_OE2) && !defined(OE_N64)
void OE_projectileImpact(const GameSprite *m, int f) { (void)m; (void)f; }
void OE_loadHostConfig(void) {}
void OE_saveHostConfig(void) {}
int OE_isRemastered(void) { return 0; }
void BrewView_begin(Render *r) { (void)r; }
void BrewView_line(Render *r, const Line *l) { (void)r; (void)l; }
void BrewView_sprite(Render *r, int s, int f, int x, int y, int a, int b, int c, int d) { (void)r; (void)s; (void)f; (void)x; (void)y; (void)a; (void)b; (void)c; (void)d; }
void BrewView_effect(Render *r, int t, int v) { (void)r; (void)t; (void)v; }
int OE_toggleRemastered(void) { return 0; }
#endif
uint32_t Plat_uptimeMs(void) { return clockMs; }
void Plat_delay(uint32_t ms) { clockMs += ms; }
int Plat_isMinimized(void) { return 0; }
void Plat_vibrate(int ms) { (void)ms; }
int Plat_pollEvents(PlatKeyEvent *e, int max, int *n) { (void)e; (void)max; *n = 0; return 1; }
void Plat_present(const uint16_t *fb, int pitch) 
{
	uint32_t h = 2166136261u;
	presents++;
	if (!frames)
		return;
	for (int y = 0; y < SCREEN_H; y++)
		for (int x = 0; x < SCREEN_W; x++)
			h = (h ^ fb[y * pitch + x]) * 16777619u;
	printf("%lu %u %08x", presents, (unsigned)clockMs, (unsigned)h);
	if (theApp)
		printf(" map %d state %d pos %d,%d hp %d", (int)theApp->canvas->mapId, (int)theApp->canvas->state,
		       (int)theApp->canvas->viewX, (int)theApp->canvas->viewY, (int)theApp->player->HEALTH);
	printf("\n");
	if (frames && getenv("DUMP") && presents == strtoul(getenv("DUMP"), NULL, 10)) {
		FILE *f = fopen(getenv("DUMPTO"), "wb");
		fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
		for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
			unsigned c = fb[i];
			fputc((int)(c >> 11) << 3, f);
			fputc((int)(c >> 5 & 63) << 2, f);
			fputc((int)(c & 31) << 3, f);
		}
		fclose(f);
		exit(0);
	}
}
void Plat_showError(const char *t, const char *m) { printf("ERROR %s: %s\n", t, m); abort(); }
void Plat_setWindowTitle(const char *t) { printf("FATAL %s\n", t); abort(); }
void Audio_stop(int ch) { (void)ch; }
void Audio_playRes(int ch, int id) { (void)ch; (void)id; }
int Audio_isPlaying(int ch) { (void)ch; return 0; }
void Audio_setVolume(int ch, int v) { (void)ch; (void)v; }

#ifndef OE_N64
/* What the unmodified engine needs on top. */
void Audio_play(int ch, const int16_t *pcm, int n, int rate, int loop) { (void)ch; (void)pcm; (void)n; (void)rate; (void)loop; }
static const char *dataDir = "";
const char *Plat_dataPath(const char *name)
{
	static char path[512];
	const char *saves = getenv("SAVES");
	snprintf(path, sizeof(path), "%s/%s", strstr(name, "orcsandelves") || !saves ? dataDir : saves, name);
	return path;
}
void Plat_setDataDir(const char *d) { dataDir = d; }
const char *Plat_dataDir(void) { return dataDir; }
int Plat_fileRemove(const char *name) { return remove(Plat_dataPath(name)); }
int Plat_fileExists(const char *name)
{
	FILE *f = fopen(Plat_dataPath(name), "rb");
	if (f)
		fclose(f);
	return f != NULL;
}
void Save_init(void) {}
int Save_flush(void) { return 0; }
void BrewLight_begin(Render *r) { (void)r; }
void BrewLight_floor(Render *r, int x, int y, int u, int v, int du, int dv, int n, int c) { (void)r; (void)x; (void)y; (void)u; (void)v; (void)du; (void)dv; (void)n; (void)c; }
void BrewLight_span(Render *r, int x, int y, int n, int p, int s) { (void)r; (void)x; (void)y; (void)n; (void)p; (void)s; }
void BrewLight_weapon(Render *r, int x, int y, int n, int b) { (void)r; (void)x; (void)y; (void)n; (void)b; }
void BrewLight_tagCaster(Render *r, Sprite *s) { (void)r; (void)s; }
void BrewLight_poseCaster(Render *r, int x, int y, int z, int t, int f, int fl, int m, int s) { (void)r; (void)x; (void)y; (void)z; (void)t; (void)f; (void)fl; (void)m; (void)s; }
/* The console answers "Enable sounds?" by itself. */
static void startMenu(Applet *app)
{
#ifdef GAME_OE2
	if (app->menuSystem->menu == 0x14) {
		app->sndSys->enabled = 1;
		MenuSystem_setMenu(app->menuSystem, 3);
	}
#else
	if (app->menuSystem->menuId == 0xe) {
		app->sound->enabled = 1;
		MenuSystem_setMenu(app->menuSystem, 1);
	}
#endif
}
#endif

static uint32_t seed;
static unsigned rnd(unsigned n) /* the same on every machine */
{
	seed = seed * 1664525u + 1013904223u;
	return (seed >> 12) % n;
}

/* Switch the console off and on and continue from the save, if there is one. */
static int continueSaved(Applet *app)
{
#ifdef GAME_OE2
	Save_init();
	return App_hasSaveData(app) && Game_loadSaveGame(app->game, 1);
#else
	uint8_t map[2] = {0, 0};
	IFile *f;
	Save_init();
	f = IFILEMGR_OpenFile(app->fileMgr, "SaveData", _OFM_READ);
	if (!f)
		return 0;
	IFILE_Seek(f, _SEEK_START, SaveFile_recordOffset(0));
	IFILE_Read(f, map, 2);
	IFILE_Release(f);
	if (!map[0] || !map[1]) /* no player in it yet */
		return 0;
	return Game_loadState(app->game, 1);
#endif
}

/* "views": a checksum of the view from every open tile of every level in eight
 * directions, now and then shaking, with the weapon. */
static void allViews(Applet *app)
{
	Canvas *cv = app->canvas;
	for (int map = FIRST_MAP; map < FIRST_MAP + NUM_MAPS; map++) {
		unsigned long n = 0;
		skip = 0;
		Canvas_loadMap(cv, map, 1);
		for (int k = 1; k < 4000 && (cv->mapId != map || k < 200 || (cv->state != 3 && cv->state != 7)); k++) {
			if (k % 20 == 0) {
				Applet_HandleEvent(app, EVT_KEY, AVK_SELECT, 0);
				Applet_HandleEvent(app, EVT_KEY_RELEASE, AVK_SELECT, 0);
			}
			clockMs += TICK;
			Applet_Tick(app);
		}
		for (int t = 0; t < 1024; t++)
			for (int a = 0; a < 1024 && !(app->render->mapFlags[t] & 1); a += 128) {
				const uint16_t *px = Brew_screen()->px;
				uint32_t h = 2166136261u;
				clockMs += 40;
#ifdef GAME_OE2
				app->time = (int32_t)clockMs;
				app->render->shakeEndTime = n % 5 == 0 ? (int32_t)clockMs + 1 : 0;
				app->render->shakeIntensity = 4;
#else
				app->tickTime = (int32_t)clockMs;
				cv->shakeX = n % 5 == 0 ? (int)rnd(9) - 4 : 0;
				cv->shakeY = n % 5 == 0 ? (int)rnd(9) - 4 : 0;
#endif
				if (n % 5 == 0) /* what shaking uncovers keeps the last picture */
					memset(Brew_screen()->px, 0, SCREEN_W * SCREEN_H * 2);
				/* also between two tiles and at odd angles */
				Canvas_renderView(cv, t % 32 * 64 + 32 + (n % 3 == 0 ? (int)rnd(17) - 8 : 0),
				                  t / 32 * 64 + 32 + (n % 3 == 0 ? (int)rnd(17) - 8 : 0), a + (n % 7 == 0 ? (int)rnd(120) : 0));
				for (int i = 0; i < SCREEN_W * SCREEN_H; i++)
					h = (h ^ px[i]) * 16777619u;
				printf("%d %lu %08x\n", map, n++, (unsigned)h);
				if (getenv("DUMP") && strtoul(getenv("DUMP"), NULL, 10) == (unsigned long)map * 100000 + n - 1) {
					FILE *f = fopen(getenv("DUMPTO"), "wb");
					fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
					for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
						fputc((px[i] >> 11) << 3, f);
						fputc((px[i] >> 5 & 63) << 2, f);
						fputc((px[i] & 31) << 3, f);
					}
					fclose(f);
					exit(0);
				}
			}
	}
}

int main(int argc, char **argv)
{
	static const int keys[] = {AVK_UP, AVK_UP, AVK_UP, AVK_UP, AVK_UP, AVK_SELECT, AVK_SELECT, AVK_SELECT, AVK_SELECT,
	                           AVK_LEFT, AVK_RIGHT, AVK_DOWN, AVK_1, AVK_3, AVK_7, AVK_9, AVK_0, AVK_STAR, AVK_POUND,
	                           AVK_CLR};
	int seconds = argc > 3 ? atoi(argv[3]) : 60, menuTicks = 0;
	Applet *app;
	setvbuf(stdout, NULL, _IOLBF, 0);
	seed = (uint32_t)atoi(argv[2]);
	frames = argc > 4;
	memset(sram, 0xff, sizeof(sram));
	if (Brew_init(argv[1], SCREEN_W, SCREEN_H) != 0)
		return printf("no game data\n"), 2;
	Save_init();
	app = theApp = App_create(SCREEN_W, SCREEN_H);
	Applet_HandleEvent(app, EVT_APP_START, 0, 0);
	if (argc > 4 && !strcmp(argv[4], "views")) {
		frames = 0;
		for (int k = 0; k < 1000; k++) {
			clockMs += TICK;
			Applet_Tick(app);
#ifndef OE_N64
			startMenu(app);
#endif
		}
		allViews(app);
		return 0;
	}
	for (int round = 0; round < 20; round++) {
#ifdef GAME_OE2 /* SAVEALL: keep the state of every level, the largest save there is */
		if (getenv("SAVEALL") && round > 1 && app->canvas->mapId >= 1 && app->canvas->mapId <= 7 && app->canvas->state == 3)
			Game_saveState(app->game, app->canvas->mapId, app->canvas->mapId, app->canvas->destX, app->canvas->destY,
			               app->canvas->destAngle, app->canvas->prevX, app->canvas->prevY, 3);
#endif
		uint32_t end = clockMs + (uint32_t)seconds * 1000, next = clockMs, god = clockMs;
		int map = round ? FIRST_MAP + (round / 2 + atoi(argv[2])) % NUM_MAPS : 0; /* round 0: menus and the start */
		while (map && app->canvas->state == ST_TRAVEL) { /* the travel map is only left through its end */
			Applet_HandleEvent(app, EVT_KEY, AVK_SELECT, 0);
			Applet_HandleEvent(app, EVT_KEY_RELEASE, AVK_SELECT, 0);
			clockMs += TICK;
			Applet_Tick(app);
		}
		if (map) {
			skip = 0;
			if (!(round & 1))
				Canvas_loadMap(app->canvas, map, 1);
			else if (!continueSaved(app))
				continue;
			else
				printf("round %d: continued in map %d\n", round, (int)app->canvas->mapId);
		}
		while ((int32_t)(end - clockMs) > 0) {
			int behind = frames ? 1 : (int)rnd(5);
			if (map && rnd(4) && (int32_t)(clockMs - god) > 0) {
				app->player->god = rnd(3) != 0;
				god = clockMs + 4000;
			}
			if ((int32_t)(clockMs - next) >= 0) {
				int k = keys[rnd(sizeof(keys) / sizeof(keys[0]))];
				/* now and then the menu, but not for long */
				if (app->canvas->state == 2 && ++menuTicks > 25)
					k = AVK_CLR;
				else if (app->canvas->state != 2)
					menuTicks = 0;
				if (rnd(150) == 0)
					k = AVK_SOFT1;
#ifdef GAME_OE2 /* do not leave the game */
				if (app->canvas->state == 2 && (app->menuSystem->menu == 0xd || app->menuSystem->menu == 0x76))
					k = AVK_CLR;
				if (app->canvas->state == 0 && k == AVK_CLR)
					k = AVK_SELECT;
#endif
				Applet_HandleEvent(app, EVT_KEY, k, rnd(6) ? 0 : 0x40);
				Applet_HandleEvent(app, EVT_KEY_RELEASE, k, 0);
				next = clockMs + 60 + rnd(400);
			}
			if (Brew_quitRequested())
				return printf("quit from the menu in round %d\n", round), 0;
			do {
				skip = behind > 1;
				clockMs += TICK;
				Applet_Tick(app);
				Save_flush();
#ifndef OE_N64
				startMenu(app);
#endif
			} while (--behind > 0 && !Brew_quitRequested());
			skip = 0;
		}
		printf("round %d: map %d state %d pos %d,%d presents %lu heap %dK\n", round, (int)app->canvas->mapId,
		       (int)app->canvas->state, (int)(app->canvas->destX >> 6), (int)(app->canvas->destY >> 6), presents,
		       (int)(mallinfo2().uordblks >> 10));
	}
	return 0;
}
