/* platform.h on libdragon: display, controller, clock, SRAM and rumble. */
#include <libdragon.h>
#include <string.h>

#include "game.h"
#include "n64_port.h"
#include "n64_save.h"

/* ---------------------------------------------------------------- display */

static int displayUp, skipPresent;

static volatile uint32_t vblanks;
static void onVblank(void) { vblanks++; }

int Plat_init(int w, int h, const char *title)
{
	(void)w;
	(void)h;
	(void)title;
	if (!displayUp) {
		resolution_t res = RESOLUTION_320x240;
		res.overscan_margin = VI_CRT_MARGIN; /* the HUD draws right up to the edges */
		display_init(res, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
		register_VI_handler(onVblank);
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

uint16_t *N64_beginView(uint16_t *fb, int bytes)
{
	data_cache_hit_writeback_invalidate(fb, (unsigned long)bytes);
	return UncachedAddr(fb);
}

uint16_t *N64_endView(uint16_t *fb) { return CachedAddr(fb); }

/* RGB565 -> RGBA5551, four pixels per store (the frame buffer is uncached). */
static void blit565(uint64_t *restrict d, const uint64_t *restrict s, int count)
{
	const uint64_t rg = 0xFFC0FFC0FFC0FFC0ull, b = 0x001F001F001F001Full, a = 0x0001000100010001ull;
	for (; count >= 4; count -= 4, s += 4, d += 4) {
		uint64_t p0 = s[0], p1 = s[1], p2 = s[2], p3 = s[3];
		d[0] = (p0 & rg) | (p0 & b) << 1 | a;
		d[1] = (p1 & rg) | (p1 & b) << 1 | a;
		d[2] = (p2 & rg) | (p2 & b) << 1 | a;
		d[3] = (p3 & rg) | (p3 & b) << 1 | a;
	}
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
	N64_audioPump();
	Perf_begin(PERF_WAIT);
	out = freeBuffer();
	Perf_end(PERF_WAIT);
	Perf_begin(PERF_PRESENT);
	for (int y = 0; y < SCREEN_H; y++)
		blit565((uint64_t *)((uint8_t *)out->buffer + y * out->stride),
		        (const uint64_t *)(const void *)(fb + y * pitch), SCREEN_W / 4);
	display_show(out);
	Perf_end(PERF_PRESENT);
	Perf_frame();
	N64_audioPump();
}

void N64_fatal(const char *title, const char *msg)
{
	surface_t *fb;
	int x = 24, y = 56;
	char c[2] = {0, 0};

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

uint32_t Plat_uptimeMs(void) { return (uint32_t)get_ticks_ms(); }
void Plat_delay(uint32_t ms) { wait_ms(ms); }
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
	case B_CU: return play ? AVK_0 : AVK_UP;    /* quick potion menu */
	case B_CD: return play ? AVK_9 : AVK_DOWN;  /* pass turn */
	case B_CL: return play ? AVK_1 : AVK_LEFT;  /* strafe */
	case B_CR: return play ? AVK_3 : AVK_RIGHT;
	default: return 0;
	}
}

int Plat_pollEvents(PlatKeyEvent *ev, int max, int *count)
{
	static uint32_t held;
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

int SaveHw_write(const uint8_t *buf)
{
	sram_write(buf, 0, SAVE_SRAM_SIZE);
	sram_read(verify, 0, SAVE_SRAM_SIZE);
	return memcmp(buf, verify, SAVE_SRAM_SIZE) == 0;
}
