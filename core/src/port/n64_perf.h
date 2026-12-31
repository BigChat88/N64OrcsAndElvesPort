/* Per-frame time by phase. Same idea as pd_perf in N64DoomRPGPort; here it
 * only exists in test builds (make SCRIPT=1) and costs nothing otherwise. */
#ifndef N64_PERF_H
#define N64_PERF_H

enum { PERF_FLATS, PERF_WALK, PERF_WALLS, PERF_SPRITES, PERF_WEAPON, PERF_HUD, PERF_HUDTOP, PERF_PRESENT, PERF_WAIT, PERF_SOUND, PERF_SLOTS };

#ifdef OE_SCRIPT
void Perf_begin(int slot);
void Perf_end(int slot);
unsigned long Perf_total(int slot);
void Perf_pace(unsigned long fields); /* a picture stayed that long */
void Perf_frame(void);  /* one picture was shown */
void Perf_report(void); /* log the averages and start over */
#else
#define Perf_begin(slot) ((void)0)
#define Perf_end(slot) ((void)0)
#define Perf_frame() ((void)0)
#define Perf_report() ((void)0)
#endif
#endif
