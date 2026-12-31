/* Part of render.c in both games: walls and sprites, drawn by columns.
 *
 * What differs between the engines comes from their render_local.h:
 * VIEW_TEXELS(render), Render_pitch(render) in pixels, VIEW_SPAN(...) to call a
 * span drawer, VIEW_SPAN_FN(span) for its function. */

/* What walls and sprites use per column, in one piece so that no two parts of it
 * want the same lines of the 8 KB data cache. */
HotData hot;

/* A wall drew rows [top, bottom) of column x. */
HOT_CODE static void coverColumn(int x, int top, int bottom) {
  int hasUpper = hot.upperTop[x] != hot.upperBottom[x];
  if (hasUpper && top <= hot.upperBottom[x] && bottom >= hot.upperTop[x]) {
    /* joins the upper range: take it in and place the sum again */
    if (hot.upperTop[x] < top)
      top = hot.upperTop[x];
    if (hot.upperBottom[x] > bottom)
      bottom = hot.upperBottom[x];
    hasUpper = 0;
    hot.upperTop[x] = hot.upperBottom[x] = 0;
  }
  if (top <= hot.flatBottom[x] && bottom >= hot.flatTop[x]) {
    if (top < hot.flatTop[x])
      hot.flatTop[x] = (int16_t)top;
    if (bottom > hot.flatBottom[x])
      hot.flatBottom[x] = (int16_t)bottom;
  } else if (!hasUpper && bottom < hot.flatTop[x]) {
    hot.upperTop[x] = (int16_t)top;
    hot.upperBottom[x] = (int16_t)bottom;
  } else {
    flatGaps = 1;
  }
}

/* Walls collect the slices of four neighbouring columns and write the rows they
 * share with one 64-bit store, working out repeated columns only once. */
#define MAX_SLICES 4 /* per column: a wall is at most 256 units tall */
typedef struct {
  int y, len; /* rows */
  const uint8_t *tex;
  const uint16_t *pal; /* (a wall may have two textures, one above the other) */
  int32_t f, du; /* texel tex[f >> 12], f += du per row */
} WallSlice;
typedef struct {
  int slices[4];
  WallSlice slice[4][MAX_SLICES];
} WallGroup;

HOT_CODE static void wallRows(uint16_t *dst, int stride, const WallSlice *w,
                              int from, int to) {
  const uint8_t *tex = w->tex;
  const uint16_t *pal = w->pal;
  int32_t du = w->du, f = w->f + rmul(du, from - w->y);
  int n = to - from;
  dst += rmul(stride, from);
  for (; n > 0; n--) {
    *dst = pal[tex[f >> 12]];
    f += du;
    dst += stride;
  }
}

/* n rows of four columns. A wall seen head-on and enlarged repeats the same
 * texture column at the same scale: sameC says that column C equals the one to
 * its left, whose pixel is then used again. */
static inline __attribute__((always_inline)) void
fourColumns(uint16_t *p, int stride, const uint16_t *pal, const WallSlice *const *w,
            int from, int n, const int same1, const int same2, const int same3) {
  const uint8_t *t0 = w[0]->tex, *t1 = w[1]->tex, *t2 = w[2]->tex, *t3 = w[3]->tex;
  int32_t d0 = w[0]->du, d1 = w[1]->du, d2 = w[2]->du, d3 = w[3]->du;
  int32_t f0 = w[0]->f + rmul(d0, from - w[0]->y), f1 = w[1]->f + rmul(d1, from - w[1]->y);
  int32_t f2 = w[2]->f + rmul(d2, from - w[2]->y), f3 = w[3]->f + rmul(d3, from - w[3]->y);
  for (; n > 0; n--) {
    uint32_t c0 = pal[t0[f0 >> 12]];
    uint32_t c1 = same1 ? c0 : pal[t1[f1 >> 12]];
    uint32_t c2 = same2 ? c1 : pal[t2[f2 >> 12]];
    uint32_t c3 = same3 ? c2 : pal[t3[f3 >> 12]];
    f0 += d0;
    if (!same1)
      f1 += d1;
    if (!same2)
      f2 += d2;
    if (!same3)
      f3 += d3;
    *(uint64_t *)(void *)p = (uint64_t)(c0 << 16 | c1) << 32 | (c2 << 16 | c3);
    p += stride;
  }
}

static int sameColumn(const WallSlice *a, const WallSlice *b) {
  return a->tex == b->tex && a->f == b->f && a->du == b->du && a->y == b->y;
}

HOT_CODE static void sharedRows(uint16_t *p, int stride, const uint16_t *pal,
                       const WallSlice *const *w, int from, int n) {
  switch (sameColumn(w[0], w[1]) << 2 | sameColumn(w[1], w[2]) << 1 |
          sameColumn(w[2], w[3])) {
  case 0: fourColumns(p, stride, pal, w, from, n, 0, 0, 0); break;
  case 1: fourColumns(p, stride, pal, w, from, n, 0, 0, 1); break;
  case 2: fourColumns(p, stride, pal, w, from, n, 0, 1, 0); break;
  case 3: fourColumns(p, stride, pal, w, from, n, 0, 1, 1); break;
  case 4: fourColumns(p, stride, pal, w, from, n, 1, 0, 0); break;
  case 5: fourColumns(p, stride, pal, w, from, n, 1, 0, 1); break;
  case 6: fourColumns(p, stride, pal, w, from, n, 1, 1, 0); break;
  default: fourColumns(p, stride, pal, w, from, n, 1, 1, 1); break;
  }
}

/* Draw and empty the group whose first column is x. */
HOT_CODE static void drawWallGroup(Render *render, WallGroup *g, int x) {
  uint16_t *dst = render->framebuffer + x;
  int stride = Render_pitch(render);
  int n = g->slices[0];

  if (((uintptr_t)dst & 7) != 0 || n != g->slices[1] || n != g->slices[2] ||
      n != g->slices[3]) {
    /* the end of a wall, or the view is shaking */
    for (int c = 0; c < 4; c++)
      for (int i = 0; i < g->slices[c]; i++) {
        const WallSlice *w = &g->slice[c][i];
        wallRows(dst + c, stride, w, w->y, w->y + w->len);
      }
    n = 0;
  }
  for (int i = 0; i < n; i++) {
    const WallSlice *w[4];
    int from = -0x8000, to = 0x7fff;
    for (int c = 0; c < 4; c++) {
      w[c] = &g->slice[c][i];
      if (w[c]->y > from)
        from = w[c]->y;
      if (w[c]->y + w[c]->len < to)
        to = w[c]->y + w[c]->len;
    }
    if (from >= to || w[0]->pal != w[1]->pal || w[0]->pal != w[2]->pal ||
        w[0]->pal != w[3]->pal)
      from = to = w[0]->y; /* nothing in common */
    for (int c = 0; c < 4; c++) {
      int end = w[c]->y + w[c]->len;
      if (from == to) {
        wallRows(dst + c, stride, w[c], w[c]->y, end);
      } else {
        wallRows(dst + c, stride, w[c], w[c]->y, from);
        wallRows(dst + c, stride, w[c], to, end);
      }
    }
    if (from < to) {
      sharedRows(dst + rmul(stride, from), stride, w[0]->pal, w, from, to - from);
    }
  }
  g->slices[0] = g->slices[1] = g->slices[2] = g->slices[3] = 0;
}

/* ---- drawing the runs of a sprite ---- */

/* Adding a flame to the view reads and writes uncached memory for every pixel.
 * Collect four columns of the sprite in the cache instead and add them with one
 * 64-bit read and write per row. Bit 0 of every colour of an additive palette is
 * set (Render_setPalette) and marks the pixels that were drawn. */
#define LANES(v) ((v) * 0x0001000100010001ull)
static int addFrom = MAX_VIEW_H, addTo;
static int addTop[4], addBottom[4]; /* the rows each column has so far */
static int addX; /* the first of the four columns, plus Runs.shift */

HOT_CODE static void flushAdd(const Render *render, int x) {
  int stride = Render_pitch(render) / 4;
  uint64_t *p = (uint64_t *)(void *)(render->framebuffer + x) + rmul(stride, addFrom);
  for (int y = addFrom; y < addTo; y++, p += stride) {
    uint64_t s = hot.addRows[y], drawn, sum, carry, d;
    if (!s)
      continue;
    hot.addRows[y] = 0;
    drawn = s & LANES(1);
    d = *p;
    /* Span_drawAdditive for four pixels. The lowest bit of every channel does
     * not count, so halving keeps the carries inside the 16 bits. */
    sum = ((s >> 1) & LANES(0x7bef)) + ((d >> 1) & LANES(0x7bef));
    carry = sum & LANES(0x8410);
    sum = ((sum & LANES(0x7bef)) | carry >> 1 | carry >> 2 | carry >> 3) << 1;
    if (drawn != LANES(1)) {
      uint64_t mask = (drawn << 16) - drawn;
      sum = (sum & mask) | (d & ~mask);
    }
    *p = sum;
  }
  addFrom = MAX_VIEW_H;
  addTo = 0;
  addBottom[0] = addBottom[1] = addBottom[2] = addBottom[3] = 0;
}

/* One run of n rows for `same` equal columns, the first of them x. `shift` is
 * how far the 64-bit groups are from multiples of four. */
HOT_CODE static void blendRun(const Render *render, int x, int same, int shift, int y,
                              int64_t u, int du, int n) {
  const uint8_t *tex = VIEW_TEXELS(render) + (int32_t)(u >> 12);
  const uint16_t *pal = render->curPalette;
  int32_t f = (int32_t)(u & 0xfff);
  int c = (x + shift) & 3;
  uint16_t *p;

  if (y < addBottom[c] && y + n > addTop[c]) /* pushed down by the ceiling: adds twice */
    flushAdd(render, x - c);
  for (int i = c; i < c + same; i++) {
    if (addBottom[i] == 0) {
      addTop[i] = y;
      addBottom[i] = y + n;
    } else if (y < addTop[i]) {
      addTop[i] = y;
    } else {
      addBottom[i] = y + n;
    }
  }
  if (y < addFrom)
    addFrom = y;
  if (y + n > addTo)
    addTo = y + n;
  p = (uint16_t *)(void *)&hot.addRows[y] + c;
  if (same == 4) {
    for (; n > 0; n--, p += 4, f += du) {
      uint32_t v = pal[tex[f >> 12]];
      v |= v << 16;
      *(uint64_t *)(void *)p = (uint64_t)v << 32 | v;
    }
  } else if (same == 1) {
    for (; n > 0; n--, p += 4, f += du)
      *p = pal[tex[f >> 12]];
  } else {
    for (; n > 0; n--, p += 4, f += du) {
      uint16_t v = pal[tex[f >> 12]];
      p[0] = v;
      p[1] = v;
      if (same > 2)
        p[2] = v;
    }
  }
}

/* The same for opaque sprites, straight to the view. */
HOT_CODE static void plainRun(Render *render, int x, int same, int y, int64_t u, int du,
                              int n) {
  const uint8_t *tex = VIEW_TEXELS(render) + (int32_t)(u >> 12);
  const uint16_t *pal = render->curPalette;
  int32_t f = (int32_t)(u & 0xfff);
  int stride = Render_pitch(render);
  uint16_t *p = render->framebuffer + rmul(stride, y) + x;

  if (same == 1) {
    for (; n > 0; n--, p += stride, f += du)
      *p = pal[tex[f >> 12]];
  } else if (same == 4) {
    for (; n > 0; n--, p += stride, f += du) {
      uint32_t v = pal[tex[f >> 12]];
      v |= v << 16;
      *(uint64_t *)(void *)p = (uint64_t)v << 32 | v;
    }
  } else if (same == 2 && ((uintptr_t)p & 3) == 0) {
    for (; n > 0; n--, p += stride, f += du) {
      uint32_t v = pal[tex[f >> 12]];
      *(uint32_t *)(void *)p = v << 16 | v;
    }
  } else {
    for (; n > 0; n--, p += stride, f += du) {
      uint16_t v = pal[tex[f >> 12]];
      p[0] = v;
      p[1] = v;
      if (same > 2)
        p[2] = v;
    }
  }
}

typedef struct {
  void *span;
  int adds, plain, shift;
} Runs;

static inline __attribute__((always_inline)) void beginRuns(Runs *r, const Render *render,
                                                            void *span) {
  r->span = span;
  r->adds = VIEW_SPAN_FN(span) == Span_drawAdditive;
  r->plain = VIEW_SPAN_FN(span) == Span_drawNormal;
  r->shift = (int)((uintptr_t)render->framebuffer >> 1) & 3;
}
static inline __attribute__((always_inline)) void addColumn(const Runs *r, Render *render,
                                                            int x) {
  int group = (x + r->shift) & ~3;
  if (r->adds && group != addX) {
    if (addTo)
      flushAdd(render, addX - r->shift);
    addX = group;
  }
}
static inline __attribute__((always_inline)) void
drawRun(const Runs *r, Render *render, int x, int same, int y, int64_t u, int du, int n) {
  if (r->adds)
    blendRun(render, x, same, r->shift, y, u, du, n);
  else if (r->plain)
    plainRun(render, x, same, y, u, du, n);
  else
    VIEW_SPAN(r->span, render, x, y, u, du, n);
}
static inline __attribute__((always_inline)) void endRuns(const Runs *r, Render *render) {
  if (addTo)
    flushAdd(render, addX - r->shift);
}

/* For the weapon (Render_draw2DSprite), column by column. */
static Runs weapon;
void Render_beginRuns(Render *render, void *span) { beginRuns(&weapon, render, span); }
void Render_drawRun(Render *render, int x, int y, int64_t u, int du, int n) {
  if (n <= 0)
    return;
  addColumn(&weapon, render, x);
  drawRun(&weapon, render, x, 1, y, u, du, n);
}
void Render_endRuns(Render *render) { endRuns(&weapon, render); }
