/* Resources and start-up: the .bar and .mod come from the ROM file system. */
#include <stdio.h>

#include "game.h"
#include "n64_bar.h"
#include "n64_port.h"

#ifdef GAME_OE2
#define GAME_FILE "orcsandelves2"
#else
#define GAME_FILE "orcsandelves"
#endif

uint8_t *Brew_takeResource(int resId, size_t *size)
{
	uint8_t *d = RomBar_load(resId, size);
	N64_audioPump(); /* map loads read many resources in a row */
	return d;
}

int ISHELL_LoadResString(int resId, char *buf, int bufSize)
{
	int len = RomBar_loadString(resId, buf, bufSize);
	return len < 0 ? 0 : len;
}

int Brew_init(const char *dataDir, int screenW, int screenH)
{
	char path[64];
	snprintf(path, sizeof(path), "%s/" GAME_FILE ".bar", dataDir);
	if (RomBar_open(path) != 0)
		return -1;
	snprintf(path, sizeof(path), "%s/" GAME_FILE ".mod", dataDir);
	if (ModData_open(&g_mod, path) != 0)
		return -2;
	Brew_initScreen(screenW, screenH);
	return Brew_screen() ? 0 : -3;
}

void Brew_shutdown(void)
{
	RomBar_close();
	ModData_close(&g_mod);
}
