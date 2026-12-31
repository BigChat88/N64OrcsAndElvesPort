/* What the renderers of both games share on the console: included by their
 * render_local.h, which also names their fields (VIEW_*). */
#ifndef N64_VIEW_H
#define N64_VIEW_H

/* Rows of each view column covered by opaque walls this frame: one range
 * [top, bottom) that touches the horizon, and possibly a separate one above it
 * (the wall over a doorway). The floor and ceiling fill only the rest. */
#define MAX_VIEW_W 320
#define MAX_VIEW_H 240
extern int flatGaps; /* a wall left a gap this scheme cannot describe */
typedef struct {
  int16_t flatTop[MAX_VIEW_W], flatBottom[MAX_VIEW_W];
  int16_t upperTop[MAX_VIEW_W], upperBottom[MAX_VIEW_W]; /* empty: top == bottom */
  uint64_t addRows[MAX_VIEW_H]; /* see flushAdd */
  uint16_t workPalette[256];    /* instead of the one in Render */
} HotData;
extern HotData hot;
/* The rows shake alone leaves open: a letterbox narrows clipY0/clipY1 further. */
extern int viewOpenY0, viewOpenY1;
void Render_markFlats(Render *render);
void Render_beginGaps(Render *render);
/* hidden: per strip of 8 columns the blocks of 8 rows not to draw, or NULL */
void Render_fillGaps(Render *render, const uint32_t *hidden);
/* The code run for every wall, sprite and floor row. In a section of their own
 * the linker puts these functions next to each other: those of one file together
 * fit in the 16 KB instruction cache, scattered they keep throwing each other out
 * of it, at up to half the speed. Look at its size after adding to it. */
#define HOT_CODE __attribute__((section(".text.oe_hot")))
/* The runs of a 2D sprite, column by column. */
void Render_beginRuns(Render *render, void *span);
void Render_drawRun(Render *render, int x, int y, int64_t u, int du, int n);
void Render_endRuns(Render *render);
#endif
