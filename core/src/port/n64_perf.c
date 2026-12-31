#include "n64_perf.h"

#ifdef OE_SCRIPT
#include <libdragon.h>

static uint32_t begin[PERF_SLOTS], total[PERF_SLOTS], frames, first, last, worst;

void Perf_begin(int slot) { begin[slot] = (uint32_t)get_ticks_us(); }
void Perf_end(int slot) { total[slot] += (uint32_t)get_ticks_us() - begin[slot]; }

static uint32_t pace[6];
void Perf_pace(unsigned long fields) { pace[fields < 5 ? fields : 5]++; }

unsigned long Perf_total(int slot) { return total[slot]; }

void Perf_frame(void)
{
	uint32_t now = (uint32_t)get_ticks_us();
	if (!first)
		first = now;
	else {
		frames++;
		if (now - last > worst)
			worst = now - last;
	}
	last = now;
}

void Perf_report(void)
{
	static const char *const names[PERF_SLOTS] = {"flats", "walk", "walls", "sprites", "weapon", "hud", "hudtop", "present", "wait", "sound"};
	uint32_t n = frames ? frames : 1, avg = (last - first) / n;
	debugf("PERF frames=%lu frame=%luus worst=%luus fps=%lu.%lu |", frames, avg, worst,
	       avg ? 1000000 / avg : 0, avg ? (10000000 / avg) % 10 : 0);
	for (int i = 0; i < PERF_SLOTS; i++) {
		debugf(" %s=%lu", names[i], total[i] / n);
		total[i] = 0;
	}
	debugf(" fields");
	for (int i = 0; i < 6; i++) {
		debugf(" %d:%lu", i, pace[i]);
		pace[i] = 0;
	}
	debugf("\n");
	frames = first = worst = 0;
}
#endif
