/* Console self-test (make selftest): runs the port layer on the real machine or
 * an emulator with synthetic data, so it needs no game files. */
#include <libdragon.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"
#include "n64_bar.h"
#include "n64_port.h"
#include "n64_save.h"

static char report[600];
static int failed;

static void line(const char *what, int ok)
{
	strcat(report, ok ? "OK    " : "FAIL  ");
	strcat(report, what);
	strcat(report, "\n");
	debugf("selftest: %s %s\n", ok ? "OK" : "FAIL", what);
	failed |= !ok;
}

static int save_round_trip(void)
{
	IFileMgr *m = IFILEMGR_Get();
	uint8_t b[4] = {0};
	IFile *f;
	Save_init();
	if (IFILEMGR_Test(m, "SaveData") == SUCCESS)
		IFILEMGR_Remove(m, "SaveData");
	f = IFILEMGR_OpenFile(m, "SaveData", _OFM_CREATE);
	if (!f || IFILE_Seek(f, _SEEK_START, 34000) != SUCCESS || IFILE_Write(f, "SAVE", 4) != 4)
		return 0;
	IFILE_Release(f);
	if (Save_flush() != 1)
		return 0;
	Save_init(); /* reload from SRAM */
	f = IFILEMGR_OpenFile(m, "SaveData", _OFM_READ);
	if (!f || IFILE_Size(f) != 34004)
		return 0;
	IFILE_Seek(f, _SEEK_START, 34000);
	IFILE_Read(f, b, 4);
	IFILE_Release(f);
	return !memcmp(b, "SAVE", 4);
}

int main(void)
{
	size_t n = 0;
	uint8_t *d;
	uint32_t t;
	int ok = 1, ms;
	char text[40];

	debug_init_isviewer();
	joypad_init();
	line("8 MB of memory", get_memory_size() >= 8 * 1024 * 1024);
	line("ROM file system", dfs_init(DFS_DEFAULT_LOCATION) == DFS_ESUCCESS);
	line("archive index", RomBar_open("rom:/test.bar") == 0);
	for (int i = 0; i < 9; i++) {
		static const size_t sizes[6] = {0, 1, 5000, 70000, 108000, 120000};
		d = RomBar_load(6000 + i, &n);
		ok &= d != NULL && n == sizes[(i + 3) % 6];
		free(d);
	}
	line("inflate resources", ok);
	line("save to SRAM", save_round_trip());

	N64_playIntro();
	Plat_init(SCREEN_W, SCREEN_H, "");
	Audio_init();
	Audio_setVolume(0, 80);
	Audio_playRes(0, 1);
	line("sound starts", Audio_isPlaying(0));
	Audio_playRes(1, 9999);
	line("missing sound is silent", !Audio_isPlaying(1));
	t = Plat_uptimeMs();
	while (Audio_isPlaying(0) && Plat_uptimeMs() - t < 6000)
		N64_audioPump();
	ms = (int)(Plat_uptimeMs() - t);
	line("sound ends on time", ms > 1700 && ms < 2600);

	Brew_initScreen(SCREEN_W, SCREEN_H);
	for (int y = 0; y < SCREEN_H; y++)
		for (int x = 0; x < SCREEN_W; x++)
			Brew_screen()->px[y * SCREEN_W + x] =
				(uint16_t)(y < 80 ? (x / 10) << 11 : y < 160 ? (x / 5) << 5 : x / 10);
	/* every RGB565 value through the RSP, against the plain formula */
	ok = 1;
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++)
		Brew_screen()->px[i] = (uint16_t)i;
	{
		extern surface_t *N64_lastShown;
		IDISPLAY_Update();
		for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
			uint16_t c = (uint16_t)i, want = (uint16_t)((c & 0xffc0) | (c & 0x1f) << 1 | 1);
			const uint16_t *row = (const uint16_t *)((uint8_t *)UncachedAddr(N64_lastShown->buffer) +
			                                         (i / SCREEN_W) * N64_lastShown->stride);
			ok &= row[i % SCREEN_W] == want;
		}
	}
	line("RSP copies the picture right", ok);
	t = (uint32_t)get_ticks_us();
	for (int i = 0; i < 60; i++)
		IDISPLAY_Update();
	ms = (int)(((uint32_t)get_ticks_us() - t) / 60);
	snprintf(text, sizeof(text), "60 frames, %d us each", ms);
	line(text, ms < 34000);
	wait_ms(4000);
	N64_fatal(failed ? "SELF-TEST FAILED" : "SELF-TEST PASSED", report);
}
