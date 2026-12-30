/* Sound: tools/pmd2wav decodes the game's QCELP sounds on the PC and the
 * app/build_rom.py packs them as rom:/snd/<resource id>.wav64, streamed from ROM. */
#include <libdragon.h>
#include <stdio.h>

#include "n64_perf.h"
#include "n64_port.h"
#include "platform.h"

#define OUTPUT_RATE 22050

static int up;
static wav64_t wav[AUDIO_CHANNELS];
static int isOpen[AUDIO_CHANNELS];
static float volume[AUDIO_CHANNELS];
static int playing[AUDIO_CHANNELS]; /* resource id */
static int voices;

int Audio_init(void)
{
	audio_init(OUTPUT_RATE, 4);
	mixer_init(AUDIO_CHANNELS);
	mixer_set_vol(0.7f);
	up = 1;
	return 0;
}

/* The mixer adds the channels up and the output clips hard, so with n sounds
 * at once each plays at about 1/sqrt(n). From pd_sound.c in N64DoomRPGPort. */
static void rebalance(int force)
{
	static const float share[AUDIO_CHANNELS + 1] = {1.0f, 1.0f, 0.71f, 0.58f, 0.50f, 0.45f, 0.41f, 0.38f, 0.35f, 0.33f, 0.32f};
	int n = 0;
	for (int ch = 0; ch < AUDIO_CHANNELS; ch++)
		n += isOpen[ch] && mixer_ch_playing(ch);
	if (n == voices && !force)
		return;
	voices = n;
	for (int ch = 0; ch < AUDIO_CHANNELS; ch++)
		if (isOpen[ch])
			mixer_ch_set_vol(ch, volume[ch] * share[n], volume[ch] * share[n]);
}

void N64_audioPump(void)
{
	if (!up)
		return;
	Perf_begin(PERF_SOUND);
	rebalance(0);
	mixer_try_play();
	Perf_end(PERF_SOUND);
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
	/* the same sound still ringing on another channel would only add up to noise */
	for (int c = 0; c < AUDIO_CHANNELS; c++)
		if (isOpen[c] && playing[c] == resId && mixer_ch_playing(c))
			mixer_ch_stop(c);
	snprintf(path, sizeof(path), "/snd/%d.wav64", resId);
	fd = dfs_open(path); /* wav64_open asserts on a missing file */
	if (fd < 0)
		return;
	dfs_close(fd);
	snprintf(path, sizeof(path), "rom:/snd/%d.wav64", resId);
	wav64_open(&wav[ch], path);
	isOpen[ch] = 1;
	playing[ch] = resId;
	wav64_play(&wav[ch], ch);
	rebalance(1);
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
		rebalance(1);
}
