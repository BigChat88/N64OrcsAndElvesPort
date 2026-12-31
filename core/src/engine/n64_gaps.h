/* Part of render_span.c in both games: the floor and ceiling are drawn after the
 * walls, and only where those left a gap. The names in capitals are fields of
 * Render, see render_local.h; projectRow is the engine's own arithmetic. */

int viewOpenY0, viewOpenY1;
int flatGaps;

/* The rows Render_drawFloorCeiling would draw: [y0, horizon) and
 * [horizon, y1). */
static void flatRows(const Render *render, int *y0, int *horizon, int *y1) {
  *y0 = render->VIEW_Y0;
  *y1 = viewOpenY1 - viewOpenY0;
  if (render->VIEW_Y1 < viewOpenY1 && *y1 > render->VIEW_Y1)
    *y1 = render->VIEW_Y1; /* letterbox */
  *horizon = render->VIEW_HORIZON < *y1 ? render->VIEW_HORIZON : *y1;
  if (*horizon < *y0)
    *horizon = *y0;
  if (*y1 < *horizon)
    *y1 = *horizon;
}

void Render_beginGaps(Render *render) {
  int y0, horizon, y1;
  flatRows(render, &y0, &horizon, &y1);
  /* a view larger than the tables, or walls that are not drawn at all */
  flatGaps = render->VIEW_W > MAX_VIEW_W || render->VIEW_H > MAX_VIEW_H ||
             render->VIEW_NO_TEXTURE;
  for (int x = 0; x < render->VIEW_W && x < MAX_VIEW_W; x++)
  {
    hot.flatTop[x] = hot.flatBottom[x] = (int16_t)horizon;
    hot.upperTop[x] = hot.upperBottom[x] = 0;
  }
}

/* One run of a floor or ceiling row. A row is met several times when walls
 * split it, so its projection (two divisions) is kept for the frame. */
typedef struct {
  int u, v, du, dv, ready;
} FlatRow;
static void projectRow(const Render *render, int y, FlatRow *r);
static FlatRow flatRow[MAX_VIEW_H];
static const uint32_t *gapHidden; /* see "what the large sprites hide" in render.c */

HOT_CODE static void drawGap(Render *render, int x, int y, int width, int horizon) {
  FlatRow *r = &flatRow[y];
  int ceiling = y < horizon;
  if (!r->ready) {
    projectRow(render, y, r);
    r->ready = 1;
  }
  for (int end = x + width; x < end; x += width) {
    width = end - x;
    if (gapHidden) { /* leave out the blocks that a sprite is going to fill */
      int row = y >> 3, next;
      while (x < end && gapHidden[x >> 3] >> row & 1)
        x = (x | 7) + 1;
      if (x >= end)
        return;
      width = end - x;
      next = (x | 7) + 1;
      while (next < end && !(gapHidden[next >> 3] >> row & 1))
        next += 8;
      if (next < end)
        width = next - x;
    }
    Render_drawFlatSpan(render, x, y, &VIEW_TILES(render)[ceiling ? 0x400 : 0],
                        r->u + rmul(r->du, x), r->v + rmul(r->dv, x), r->du, r->dv, width,
                        ceiling ? render->VIEW_ONE_CEILING == 0 : render->VIEW_ONE_FLOOR == 0);
  }
}

/* Turn one open range of rows per column into row runs, the way Doom builds
 * its visplane spans. part 0: above everything, 1: between the upper range and
 * the horizon range, 2: below. */
HOT_CODE static void fillPart(Render *render, int part, int y0, int horizon, int y1) {
  static int16_t start[MAX_VIEW_H];
  int x1 = render->VIEW_X1;
  int t1 = 0, b1 = 0; /* open rows of the previous column */
  for (int x = render->VIEW_X0; x <= x1; x++) {
    int t2 = 0, b2 = 0;
    if (x < x1) {
      int upper = hot.upperTop[x] != hot.upperBottom[x];
      if (part == 0) {
        t2 = y0;
        b2 = upper ? hot.upperTop[x] : hot.flatTop[x];
      } else if (part == 1) {
        if (upper) {
          t2 = hot.upperBottom[x] < y0 ? y0 : hot.upperBottom[x];
          b2 = hot.flatTop[x];
        }
      } else {
        t2 = hot.flatBottom[x];
        b2 = y1;
      }
      if (b2 <= t2)
        t2 = b2 = 0;
    }
    if (t1 == t2 && b1 == b2)
      continue;
    /* close the rows that end here, then open the ones that begin */
    for (int y = t1; y < b1; y++)
      if (y < t2 || y >= b2)
        drawGap(render, start[y], y, x - start[y], horizon);
      else
        y = b2 - 1;
    for (int y = t2; y < b2; y++)
      if (y < t1 || y >= b1)
        start[y] = (int16_t)x;
      else
        y = b1 - 1;
    t1 = t2;
    b1 = b2;
  }
}

/* Fill what the walls left open. */
HOT_CODE void Render_fillGaps(Render *render, const uint32_t *hidden) {
  int y0, horizon, y1;
  gapHidden = hidden;
  flatRows(render, &y0, &horizon, &y1);
  for (int y = y0; y < y1; y++)
    flatRow[y].ready = 0;
  for (int part = 0; part < 3; part++)
    fillPart(render, part, y0, horizon, y1);
}
