/* platform.h on libdragon: display, controller, clock, SRAM and rumble. */
#include <libdragon.h>
#include <string.h>

#include "game.h"
#include "n64_port.h"
#include "n64_save.h"

/* ---------------------------------------------------------------- display */

static int displayUp, skipPresent;

/* the screen copy: see startBlit */
DEFINE_RSP_UCODE(rsp_blit565);
static uint32_t blitId;

static volatile uint32_t vblanks;
static void onVblank(void) { vblanks++; }

/* The game's clock counts processor cycles, and an overclocked processor counts
 * them faster: the whole game would speed up. The picture does not, so time the
 * processor against it, once a display is up. */
static uint32_t ticksPerMs;

static uint32_t nextField(void)
{
	uint32_t line = *VI_V_CURRENT & ~1u, now;
	while ((now = *VI_V_CURRENT & ~1u) >= line)
		line = now;
	return TICKS_READ();
}

void N64_calibrateClock(void)
{
	enum { FIELDS = 6 };
	const float nominal = (float)TICKS_PER_SECOND / 1000;
	float speed;
	uint32_t t;
	if (ticksPerMs)
		return;
	nextField(); /* the mode was only just set */
	t = nextField();
	for (int i = 1; i < FIELDS; i++)
		nextField();
	t = nextField() - t;
	speed = (float)t * vi_get_refresh_rate() / FIELDS / (float)TICKS_PER_SECOND;
	debugf("clock: %d%% of the normal speed\n", (int)(speed * 100 + 0.5f));
	if (speed > 0.97f && speed < 1.03f)
		speed = 1; /* a normal console: its nominal clock is more exact */
	ticksPerMs = (uint32_t)(nominal * speed);
}

int Plat_init(int w, int h, const char *title)
{
	(void)w;
	(void)h;
	(void)title;
	if (!displayUp) {
		resolution_t res = RESOLUTION_320x240;
		res.overscan_margin = VI_CRT_MARGIN; /* the HUD draws right up to the edges */
		display_init(res, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
		N64_calibrateClock();
		register_VI_handler(onVblank);
		N64_lockedFps = (int)(vi_get_refresh_rate() / 2 + 0.5f);
		rspq_init();
		blitId = rspq_overlay_register(&rsp_blit565);
	}
	displayUp = 1;
	return 0;
}

void Plat_shutdown(void) {}

void N64_setSkipPresent(int skip) { skipPresent = skip; }
int OE_shouldSkipPresent(void) { return skipPresent; }
void OE_captureWorld(const int16_t *rect) { (void)rect; }
void OE_captureRenderedWorld(Render *render) { (void)render; }
void OE_invalidateLighting(void) {}

int N64_letterbox;
int N64_presentLater;

uint16_t *N64_beginView(uint16_t *fb, int bytes)
{
	data_cache_hit_writeback_invalidate(fb, (unsigned long)bytes);
	return UncachedAddr(fb);
}

uint16_t *N64_uncachedView(uint16_t *fb) { return UncachedAddr(fb); }
void N64_flushCache(void) { data_cache_index_writeback_invalidate(KSEG0_START_ADDR, 8 * 1024); }
uint16_t *N64_endView(uint16_t *fb) { return CachedAddr(fb); }

/* The RSP turns the engine's RGB565 frame into the display's RGBA5551. */
surface_t *N64_lastShown; /* for the self-test */
static surface_t *blitting; /* shown once the RSP is through with it */
static rspq_syncpoint_t blitDone;
static uint32_t shownAt; /* field of the last display_show */

static void startBlit(surface_t *out, const uint16_t *fb)
{
	enum { ROWS = 16 }; /* per command: the sound gets its turn in between */
	/* what the HUD drew may still be in the cache: write all of it back */
	data_cache_index_writeback_invalidate(KSEG0_START_ADDR, 8 * 1024);
	for (int y = 0; y < SCREEN_H; y += ROWS)
		rspq_write(blitId, 0, PhysicalAddr((uint8_t *)out->buffer + y * out->stride),
		           PhysicalAddr(fb + y * SCREEN_W), ROWS);
	blitDone = rspq_syncpoint_new();
	rspq_flush();
	blitting = out;
}

/* The engine's frame must not change while it is being copied. */
void N64_finishPresent(void)
{
	if (!blitting)
		return;
	Perf_begin(PERF_PRESENT);
	rspq_syncpoint_wait(blitDone);
	Perf_end(PERF_PRESENT);
	Perf_begin(PERF_WAIT);
	/* Frame lock: every picture stays for two fields or more. In fields, and not in
	 * milliseconds, so that a fast console shows them at an even pace. */
	while (N64_frameLock && vblanks - shownAt < 2)
		N64_audioPump();
#ifdef OE_SCRIPT
	Perf_pace(vblanks - shownAt);
#endif
	shownAt = vblanks;
	Perf_end(PERF_WAIT);
	Perf_begin(PERF_PRESENT);
	display_show(blitting);
	N64_lastShown = blitting;
	blitting = NULL;
	Perf_end(PERF_PRESENT);
}

/* A buffer the video interface has just let go can still be on its way to the
 * screen in ares: give it one more field. Only happens when the game is faster
 * than the display. From pd_video.c in N64DoomRPGPort. */
static surface_t *freeBuffer(void)
{
	surface_t *fb = display_try_get();
	if (!fb) {
		uint32_t v;
		fb = display_get();
		v = vblanks;
		while (vblanks == v)
			;
	}
	return fb;
}

void Plat_present(const uint16_t *fb, int pitch)
{
	surface_t *out;
	if (skipPresent)
		return;
	N64_finishPresent();
	N64_audioPump();
	Perf_begin(PERF_WAIT);
	out = freeBuffer();
	Perf_end(PERF_WAIT);
	(void)pitch; /* always SCREEN_W */
	startBlit(out, fb);
	if (!N64_presentLater)
		N64_finishPresent();
	Perf_frame();
	N64_audioPump();
}

void N64_fatal(const char *title, const char *msg)
{
	surface_t *fb;
	int x = 24, y = 56;
	char c[2] = {0, 0};

	N64_finishPresent();
	joypad_set_rumble_active(JOYPAD_PORT_1, false); /* nobody would stop it later */
	Plat_init(SCREEN_W, SCREEN_H, title);
	fb = display_get();
	graphics_fill_screen(fb, graphics_make_color(0, 0, 40, 255));
	graphics_set_color(graphics_make_color(255, 200, 80, 255), 0);
	graphics_draw_text(fb, 24, 32, title);
	graphics_set_color(graphics_make_color(255, 255, 255, 255), 0);
	for (; *msg && y < SCREEN_H - 24; msg++) {
		if (*msg == '\n' || x > SCREEN_W - 32) {
			x = 24;
			y += 12;
			if (*msg == '\n')
				continue;
		}
		c[0] = *msg;
		graphics_draw_text(fb, x, y, c);
		x += 8;
	}
	display_show(fb);
	debugf("%s\n", title);
	for (;;)
		;
}

void Plat_showError(const char *title, const char *msg) { N64_fatal(title, msg); }
/* The engine only sets a title to report a fatal error. */
void Plat_setWindowTitle(const char *title) { N64_fatal("Orcs & Elves", title); }

/* ---------------------------------------------------------------- clock */

uint32_t Plat_uptimeMs(void)
{
	return (uint32_t)(get_ticks() / (ticksPerMs ? ticksPerMs : TICKS_PER_SECOND / 1000));
}
void Plat_delay(uint32_t ms)
{
	uint32_t start = Plat_uptimeMs();
	while (Plat_uptimeMs() - start < ms)
		;
}
int Plat_isMinimized(void) { return 0; }

/* ---------------------------------------------------------------- controller */

enum { CS_PLAYING = 3, CS_AUTOMAP = 5 };
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_Z, B_START, B_L, B_R, B_CU, B_CD, B_CL, B_CR, NUM_BUTTONS };

static uint32_t rumbleEnd;
static int rumbling;

void Plat_vibrate(int ms)
{
	rumbling = ms > 0;
	rumbleEnd = Plat_uptimeMs() + (uint32_t)(ms > 1000 ? 1000 : ms);
	joypad_set_rumble_active(JOYPAD_PORT_1, rumbling);
}

static int key_for(int b)
{
	int st = g_app && g_app->canvas ? g_app->canvas->state : 0;
	int play = st == CS_PLAYING;
	switch (b) {
	case B_UP: return AVK_UP;
	case B_DOWN: return AVK_DOWN;
	case B_LEFT: return AVK_LEFT;
	case B_RIGHT: return AVK_RIGHT;
	case B_A:
	case B_Z: return AVK_SELECT;
	case B_B: return play || st == CS_AUTOMAP ? AVK_POUND : AVK_CLR;
	case B_START: return AVK_SOFT1;
	case B_L: return play ? AVK_STAR : 0;
	case B_R: return play ? AVK_7 : AVK_SOFT2;
#ifdef GAME_OE2 /* no quick potion menu */
	case B_CU: return AVK_UP;
#else
	case B_CU: return play ? AVK_0 : AVK_UP;    /* quick potion menu */
#endif
	case B_CD: return play ? AVK_9 : AVK_DOWN;  /* pass turn */
	case B_CL: return play ? AVK_1 : AVK_LEFT;  /* strafe */
	case B_CR: return play ? AVK_3 : AVK_RIGHT;
	default: return 0;
	}
}

int Plat_pollEvents(PlatKeyEvent *ev, int max, int *count)
{
	static uint32_t held = ~0u; /* a button that skipped the intro must be let go first */
	static int sent[NUM_BUTTONS]; /* key sent at press, so the release matches */
	joypad_inputs_t in;
	uint32_t now = 0;
	int n = 0;

	joypad_poll();
	in = joypad_get_inputs(JOYPAD_PORT_1);
	if (rumbling && (int32_t)(Plat_uptimeMs() - rumbleEnd) >= 0) {
		rumbling = 0;
		joypad_set_rumble_active(JOYPAD_PORT_1, false);
	}
#define DOWN(b, cond) now |= (uint32_t)((cond) ? 1 : 0) << (b)
	DOWN(B_UP, in.btn.d_up || in.stick_y > 45);
	DOWN(B_DOWN, in.btn.d_down || in.stick_y < -45);
	DOWN(B_LEFT, in.btn.d_left || in.stick_x < -45);
	DOWN(B_RIGHT, in.btn.d_right || in.stick_x > 45);
	DOWN(B_A, in.btn.a);
	DOWN(B_B, in.btn.b);
	DOWN(B_Z, in.btn.z);
	DOWN(B_START, in.btn.start);
	DOWN(B_L, in.btn.l);
	DOWN(B_R, in.btn.r);
	DOWN(B_CU, in.btn.c_up);
	DOWN(B_CD, in.btn.c_down);
	DOWN(B_CL, in.btn.c_left);
	DOWN(B_CR, in.btn.c_right);
#undef DOWN
	for (int b = 0; b < NUM_BUTTONS && n < max; b++) {
		uint32_t bit = 1u << b;
		if (!((now ^ held) & bit))
			continue;
		held ^= bit;
		if (now & bit)
			sent[b] = key_for(b);
		if (sent[b])
			ev[n++] = (PlatKeyEvent){.avk = sent[b], .down = (now & bit) != 0};
	}
	*count = n;
	return 1;
}

/* ---------------------------------------------------------------- SRAM */

static uint8_t verify[SAVE_SRAM_SIZE] __attribute__((aligned(16)));

void SaveHw_read(uint8_t *buf)
{
	sram_init();
	sram_read(buf, 0, SAVE_SRAM_SIZE);
}

int SaveHw_write(const uint8_t *buf, int at, int size)
{
	sram_write(buf, at, size);
	sram_read(verify, at, size);
	return memcmp(buf, verify, (size_t)size) == 0;
}
