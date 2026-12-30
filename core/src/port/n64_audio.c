/* Sound: tools/pmd2wav decodes the game's QCELP sounds on the PC and the
 * Makefile packs them as rom:/snd/<resource id>.wav64, streamed from ROM. */
#include <libdragon.h>
#include <stdio.h>

#include "n64_port.h"
#include "platform.h"

#define OUTPUT_RATE 22050

static int up;
static wav64_t wav[AUDIO_CHANNELS];
static int isOpen[AUDIO_CHANNELS];
static float volume[AUDIO_CHANNELS];

int Audio_init(void)
{
	audio_init(OUTPUT_RATE, 4);
	mixer_init(AUDIO_CHANNELS);
	mixer_set_vol(0.7f); /* headroom: several sounds can sum past full scale */
	up = 1;
	return 0;
}

void N64_audioPump(void)
{
	if (up)
		mixer_try_play();
}

void Audio_stop(int ch)
{
	if (!up || ch < 0 || ch >= AUDIO_CHANNELS || !isOpen[ch])
		return;
	mixer_ch_stop(ch);
	wav64_close(&wav[ch]);
	isOpen[ch] = 0;
}

void Audio_playRes(int ch, int resId)
{
	char path[40];
	int fd;
	if (!up || ch < 0 || ch >= AUDIO_CHANNELS)
		return;
	Audio_stop(ch);
	snprintf(path, sizeof(path), "/snd/%d.wav64", resId);
	fd = dfs_open(path); /* wav64_open asserts on a missing file */
	if (fd < 0)
		return;
	dfs_close(fd);
	snprintf(path, sizeof(path), "rom:/snd/%d.wav64", resId);
	wav64_open(&wav[ch], path);
	isOpen[ch] = 1;
	mixer_ch_set_vol(ch, volume[ch], volume[ch]);
	wav64_play(&wav[ch], ch);
}

int Audio_isPlaying(int ch)
{
	return up && ch >= 0 && ch < AUDIO_CHANNELS && isOpen[ch] && mixer_ch_playing(ch);
}

void Audio_setVolume(int ch, int v)
{
	if (ch < 0 || ch >= AUDIO_CHANNELS)
		return;
	volume[ch] = (float)(v < 0 ? 0 : v > 100 ? 100 : v) / 100.0f;
	if (up)
		mixer_ch_set_vol(ch, volume[ch], volume[ch]);
}
