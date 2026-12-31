/*
 * Render: per-frame view setup, BSP traversal, wall clipping/projection and
 * the two wall rasterizers (textured walls, bitshape "sprite walls").
 *
 * View space (after Render_transformPoint): x = depth (16.16), y = lateral
 * (16.16). A segment (Line layout: {x1,y1,z1, x2,y2,z2, texture, flags}) holds
 * two view-space points whose z is the texture coordinate along the wall.
 * Projection turns a point into {screen x (16.16), 1/depth scale, z*scale};
 * the rasterizers then step linearly in screen space.
 *
 * Drawing is two-pass: Render_walkBSP walks front to back, marking the columns
 * closed by solid walls (occluder pass, LINE_OCCLUDER) so hidden nodes are
 * culled, and collects the visible leaves and their sprites (depth sorted);
 * Render_renderScene then draws the leaves' walls and the sorted sprites with a
 * per-column 1/z depth test (Render.columnZ).
 */

#include "oe_hw.h"
#include "render_local.h"

/* Port helper (see game.h): 1-based sprite access; "sprite 0" reads as zero
 * like the original's memory. */
Sprite *Render_spriteAt(Render *render, int idx1) {
  static Sprite scratch; /* "sprite 0": see game.h */
  if (idx1 >= 1 &&
      idx1 <= (int)(sizeof(render->sprites) / sizeof(render->sprites[0])))
    return &render->sprites[idx1 - 1];
  scratch.scale = (uint8_t)render->numLines;
  return &scratch;
}

/* 0x0002aa68 World (x, y) -> view space with the 2x3 matrix Render.viewMatrix.
 */
HOT_CODE void Render_transformPoint(Render *r, int *pt) {
  int x = pt[0], y = pt[1];
  pt[1] =
      rmul(r->viewMatrix[3], x) + rmul(r->viewMatrix[4], y) + r->viewMatrix[5];
  pt[0] =
      rmul(r->viewMatrix[0], x) + rmul(r->viewMatrix[1], y) + r->viewMatrix[2];
}

/* 0x0001f7e8 Project a view-space point for sprite walls (scale
 * Render.width16). */
HOT_CODE void Render_projectX(Render *render, int *pt) {
  int lateral = pt[1];
  int scale = rdiv64(rlsl64(render->width16, 16), pt[0]);
  pt[1] = scale;
  pt[0] = render->centerX16 + (int32_t)(rmul64(lateral, scale) >> 17);
  pt[2] = rmul(scale, pt[2]);
}

/* 0x0001f834 Project a view-space point for textured walls (scale
 * Render.maxX16). */
HOT_CODE void Render_projectY(Render *render, int *pt) {
  int lateral = pt[1];
  int scale = rdiv64(rlsl64(render->maxX16, 16), pt[0]);
  pt[1] = scale;
  pt[0] = render->centerX16 + (int32_t)(rmul64(lateral, scale) >> 17);
  pt[2] = rmul(scale, pt[2]);
}

/* 0x000071c0 Replace the point `out` (one end of seg) by the crossing of seg
 * with a clip plane; d0/d1 are the signed plane distances (t = -d0/(d1-d0)). */
void Render_clipLerpVertex(Render *render, int *out, int *seg, int d0, int d1) {
  int32_t negD0 = -d0;
  int64_t t = rlsl64(negD0, 16) / (int64_t)(int32_t)(d1 - d0); /* 16.16 */
  int64_t s = 0x10000 - t;

  out[0] = (int32_t)((rmul64(s, seg[0]) + rmul64(t, seg[3]) + 0x8000) >> 16);
  out[1] = (int32_t)((rmul64(s, seg[1]) + rmul64(t, seg[4]) + 0x8000) >> 16);
  out[2] = (int32_t)((rmul64(s, seg[2]) + rmul64(t, seg[5]) + 0x8000) >> 16);
}

/* 0x00007120 Clip a view-space segment {x1,y1,z1,x2,y2,z2} to the 90-degree
 * frustum (x + y >= 0, x - y >= 0) and the near plane x >= 4.0.
 * Returns 0 when nothing is left. */
HOT_CODE int Render_clipSegmentNear(Render *render, int *seg) {
  int *v1 = seg, *v2 = seg + 3;
  int a, b;

  /* left edge */
  a = seg[0] + seg[1];
  b = seg[3] + seg[4];
  if (a < 0) {
    if (b < 0)
      return 0;
    Render_clipLerpVertex(render, v1, seg, a, b);
  } else if (b < 0) {
    Render_clipLerpVertex(render, v2, seg, -a, -b);
  }

  /* right edge */
  a = seg[0] - seg[1];
  b = seg[3] - seg[4];
  if (b < 0) {
    if (a < 0)
      return 0;
    Render_clipLerpVertex(render, v2, seg, a, b);
  } else if (a < 0) {
    Render_clipLerpVertex(render, v1, seg, -a, -b);
  }

  /* near plane */
  a = seg[0] - NEAR_PLANE;
  b = seg[3] - NEAR_PLANE;
  if (b < 0) {
    if (a < 0)
      return 0;
    Render_clipLerpVertex(render, v2, seg, a, b);
  } else if (a < 0) {
    Render_clipLerpVertex(render, v1, seg, -a, -b);
  }
  return 1;
}

/* 0x0000757c Occlusion test of a BSP node's bounding box {x1,y1,x2,y2}: the
 * box edge facing the viewer is projected and the columns it covers are
 * checked. Returns 0 when the node may be visible (some column still empty),
 * 1 when it is hidden or off screen. */
int Render_isBoxOccluded(Render *render, short *bbox) {
  Line *seg = &render->seg;
  int vx = render->viewX, vy = render->viewY;
  int b0 = bbox[0], b1 = bbox[1], b2 = bbox[2], b3 = bbox[3];
  int x;

  if (render->rSkipCull ||
      Hw_freeView()) /* port: a free camera gets the whole map */
    return 0;
  /* viewer inside (or right next to) the box */
  if (b0 - 5 <= vx && vx <= b2 + 5 && b1 - 5 <= vy && vy <= b3 + 5)
    return 0;

  /* silhouette edge (corner to corner) seen from the viewer */
  if (vx < b0) {
    if (vy < b1) {
      seg->x1 = b2;
      seg->y1 = b1;
      seg->x2 = b0;
      seg->y2 = b3;
    } else if (vy < b3) {
      seg->x1 = b0;
      seg->y1 = b1;
      seg->x2 = b0;
      seg->y2 = b3;
    } else {
      seg->x1 = b0;
      seg->y1 = b1;
      seg->x2 = b2;
      seg->y2 = b3;
    }
  } else if (vx < b2) {
    if (vy < b1) {
      seg->x1 = b2;
      seg->y1 = b1;
      seg->x2 = b0;
      seg->y2 = b1;
    } else if (vy < b3) {
      return 0;
    } else {
      seg->x1 = b0;
      seg->y1 = b3;
      seg->x2 = b2;
      seg->y2 = b3;
    }
  } else {
    if (vy < b1) {
      seg->x1 = b2;
      seg->y1 = b3;
      seg->x2 = b0;
      seg->y2 = b1;
    } else {
      seg->x1 = (vy < b3) ? b2 : b0;
      seg->y1 = b3;
      seg->x2 = b2;
      seg->y2 = b1;
    }
  }

  Render_transformPoint(render, &seg->x1);
  Render_transformPoint(render, &seg->x2);
  if (Render_clipSegmentNear(render, &seg->x1)) {
    Render_projectY(render, &seg->x1);
    Render_projectY(render, &seg->x2);
    for (x = (seg->x1 + 0xffff) >> 16; x < (seg->x2 + 0xffff) >> 16; x++)
      if (render->columnZ[x] == DEPTH_EMPTY)
        return 0;
  }
  return 1;
}

/* 0x00021c8c Clip and project a view-space segment and send it to the right
 * rasterizer. Returns 1 when nothing was drawn. Map walls mark their line as
 * seen on the automap (0x80) and as visited this frame (0x800000). */
HOT_CODE int Render_drawLineSeg(Render *render, void *segp) {
  Line *seg = segp;
  int *p = &seg->x1;
  uint32_t flags;
  int result;

  if (!Render_clipSegmentNear(render, p))
    return 1;
  flags = seg->flags;
  if (flags & LINE_HIDDEN)
    return 1;
  if (flags & LINE_OCCLUDER) {
    Render_projectY(render, p);
    Render_projectY(render, p + 3);
    Render_occludeColumns(render, seg);
    return 0;
  }
  if (flags & LINE_SPRITE) {
    Render_projectX(render, p);
    Render_projectX(render, p + 3);
    return Render_rasterizeWall2(render, seg);
  }
  Render_projectY(render, p);
  Render_projectY(render, p + 3);
  result = Render_rasterizeWall(render, seg);
  if (render->curLine >= 0 &&
      !Hw_freeView()) { /* port: not seen by the player */
    if (result == 0)
      render->lines[render->curLine].flags |= 0x80;
    render->lines[render->curLine].flags |= LINE_DRAWN;
  }
  return result;
}

/* 0x000205cc Draw a world-space segment (in place: it gets transformed). Back
 * faces are skipped unless two-sided, which swaps the ends instead. The drunk
 * wobble shifts every wall except the occluders. */
HOT_CODE int Render_drawLine(Render *render, void *linep) {
  Line *line = linep;

  if (rmul(line->y2 - line->y1, line->x1 - render->viewX) +
          rmul(-(line->x2 - line->x1), line->y1 - render->viewY) <=
      0) {
    int t;
    if (!(line->flags & LINE_TWO_SIDED))
      return 1;
    t = line->x1;
    line->x1 = line->x2;
    line->x2 = t;
    t = line->y1;
    line->y1 = line->y2;
    line->y2 = t;
    t = line->z1;
    line->z1 = line->z2;
    line->z2 = t;
  }
  if (render->drunkLevel != 0 && !(line->flags & LINE_OCCLUDER)) {
    int ofs = render->drunkOfs[0];
    line->x1 += ofs;
    line->y1 += ofs;
    line->x2 += ofs;
    line->y2 += ofs;
  }
  RenderHw_line(render, line); /* port: for the GPU as well (render_hw.c) */
  Render_transformPoint(render, &line->x1);
  Render_transformPoint(render, &line->x2);
  return Render_drawLineSeg(render, line);
}

#ifdef OE_N64
#include "n64_columns.h"

/* ---- what the large sprites hide ----
 * Close up a dragon paints over most of the room, and its own parts over each
 * other. So Render_drawSprite only records what it wants drawn; the records are
 * looked at nearest first, and the blocks of 8 x 8 pixels that a large opaque
 * sprite fills completely are noted. Everything is then drawn in the original
 * order, but leaves out what lies in blocks that a later sprite fills. */
#define MAX_RECORDS 1024
#define MAX_LARGE 12
#define STRIPS (MAX_VIEW_W / 8)
#define LARGE_W 32 /* smaller ones are not worth looking at */
#define LARGE_H 48
/* how much of the view (in percent) large sprites must cover to look for hidden
 * floor and sprites, and to walk the walls twice for hidden walls */
#define HIDE_FROM 60
#define WALLS_FROM 150
typedef struct {
  Line seg;
  int32_t zOffset, spriteScale, segFlags;
  uint8_t mode, wall;
  int8_t hidden; /* index into hiddenBy, or -1 */
} SpriteRecord;
static SpriteRecord records[MAX_RECORDS];
static int numRecords, recording;
/* per strip of 8 columns, bit r: rows 8r..8r+7 are filled by one of the nearest
 * sprites 0..index */
static uint32_t hiddenBy[MAX_LARGE][STRIPS];
static int numLarge;
static const uint32_t *hidden; /* for what is being drawn */
static int depthOnly; /* Render_rasterizeWall only updates columnZ */

static int recordSprite(const Render *render, const Line *seg, int wall) {
  if (!recording)
    return 0;
  if (numRecords < MAX_RECORDS) {
    SpriteRecord *s = &records[numRecords++];
    s->seg = *seg;
    s->zOffset = render->zOffset;
    s->spriteScale = render->spriteScale;
    s->segFlags = render->segFlags;
    s->mode = render->blendMode;
    s->wall = (uint8_t)wall;
    s->hidden = -1;
  }
  return 1;
}

/* the blocks that rows [top, bottom) touch */
static inline uint32_t touchedBlocks(int top, int bottom) {
  return (uint32_t)((2ull << ((bottom - 1) >> 3)) - (1ull << (top >> 3)));
}

/* Cut the hidden blocks off both ends of rows [*top, *bottom); 0 if none is left. */
static inline int trimRows(uint32_t hiddenRows, int *top, int *bottom) {
  if (!(touchedBlocks(*top, *bottom) & ~hiddenRows))
    return 0;
  while (hiddenRows >> (*top >> 3) & 1)
    *top = (*top | 7) + 1;
  while (hiddenRows >> ((*bottom - 1) >> 3) & 1)
    *bottom = (*bottom - 1) & ~7;
  return 1;
}
#endif

/* 0x0000a0bc Textured wall: one vertical span per column, 0x75 (117) texels
 * per 64 world units in both directions. Walls flagged 0xc0010000 run from
 * the floor height to the ceiling height in 64-unit slices, each slice
 * repeating the texture. Returns 1 if nothing was drawn. */
HOT_CODE int Render_rasterizeWall(Render *render, void *segp) {
  Line *seg = segp;
  int result = 1;
  int dx = seg->x2 - seg->x1;
  int dAdX, dUdX, x, xEnd, frac, u, a;
  int texOfs;
  void *span;

  if (dx <= 0)
    return 1;
#ifdef OE_N64
  if (recordSprite(render, seg, 1))
    return 0;
#endif
  render->wallsDrawn++;

  /* per-column steps of the scale (1/z) and the texture coordinate */
  dAdX = rdiv64(rlsl64(seg->y2 - seg->y1, 16), dx);
  dUdX = rdiv64(rlsl64(seg->z2 - seg->z1, 16), dx);

  x = (seg->x1 + 0xffff) >> 16;
  xEnd = (seg->x2 + 0xffff) >> 16;
  if (render->clipX0 > x)
    x = render->clipX0;
  if (render->clipX1 < xEnd)
    xEnd = render->clipX1;
  frac = rshl(x, 16) - seg->x1;
  u = (int32_t)(rmul64(frac, dUdX) >> 16) + seg->z1;
  a = (int32_t)(rmul64(frac, dAdX) >> 16) + seg->y1;

  texOfs = render->wallMap[seg->texture].ofs;
  span = Render_setPalette(render, render->wallMap[seg->texture].palette,
                           render->blendMode);

#ifdef OE_N64
  const int plain = span == (void *)Span_drawNormal;
  const uint8_t *texels = render->texels;
  WallGroup group;
  group.slices[0] = group.slices[1] = group.slices[2] = group.slices[3] = 0;
#endif
  int prevPreA = 0, prevDepth = 0, prevScale = 0;
  for (; x < xEnd; x++) {
    int preA = a, curU = u;
    int depth, scale, column;
    int du, top, bottom, screenY;
    int64_t tex;

    a += dAdX;
    u += dUdX;
    depth = (preA == prevPreA) ? prevDepth : ((0x40000000 / preA) << 2);
    if (render->columnZ[x] < depth) {
#ifdef OE_N64
      if ((x & 3) == 3)
        drawWallGroup(render, &group, x & ~3);
#endif
      continue;
    }
    if (preA != prevPreA) {
      prevPreA = preA;
      prevDepth = depth;
      prevScale =
          rdiv64(0x1d4000000LL, preA); /* texels per screen pixel, 16.16 */
    }
    scale = prevScale;
    column = rsmulhi(scale, curU) % 0x75;
    if (!(seg->flags & LINE_NO_DEPTH))
      render->columnZ[x] = depth;
#ifdef OE_N64
    if (depthOnly)
      continue;
    const uint32_t hiddenRows = hidden ? hidden[x >> 3] : 0;
#endif

    du = scale >> 3;
    tex = (int64_t)texOfs + rmul(0x75, column);
    bottom = render->floorZ;
    top = 0x40;
#ifdef OE_N64
    int covTop = 0, covBottom = -1; /* rows this wall drew in the column */
#endif
    if (seg->flags & 0xc0010000u) {
      top = render->ceilHeight;
      bottom = render->floorHeight;
      if (!(seg->flags & LINE_FLOORCEIL))
        bottom = 0x40;
    }

    screenY = -1;
    while (top > bottom) {
      int h = 0x40, topZ, len;
      int64_t uu;

      if (seg->flags & LINE_CLIP_CEIL) {
        int zOff = render->zOffset;
        int pieceTop = zOff + top - 0x20;
        if (pieceTop > render->ceilZ) {
          /* the slice pokes through a lowered ceiling: skip its top */
          h = 0x40 - (pieceTop - render->ceilHeight);
          tex += rmul(pieceTop - render->ceilZ, 0x75) >> 6;
          top = render->ceilHeight - (zOff - 0x20);
        }
      }
      topZ = render->zOffset + top - 0x20;
      if (topZ - h < bottom)
        h = topZ - bottom;
      if (h <= 0)
        break;
      len = rmul(a, h) >> 17;
      if (screenY == -1)
        screenY =
            render->halfH -
            ((rmul(top - render->viewZ + render->zOffset - 0x20, a) + 0x8000) >>
             17);

      uu = rlsl64(tex, 12);
      if (render->clipY0 > screenY) {
        int d = screenY - render->clipY0;
        uu -= rmul(du, d);
        len += d;
        screenY = render->clipY0;
      }
      if (screenY + len > render->clipY1)
        len = render->clipY1 - screenY;
      if (len > 0) {
        result = 0;
        BrewLight_span(render, x, screenY, len, a, 0);
#ifdef OE_N64
        int y = screenY, end = screenY + len;
        if (hiddenRows) {
          if (!trimRows(hiddenRows, &y, &end))
            end = y; /* still a wall in front of the floor */
          else
            uu += rmul(du, y - screenY);
        }
        if (end == y) {
        } else if (plain && group.slices[x & 3] < MAX_SLICES) {
          WallSlice *w = &group.slice[x & 3][group.slices[x & 3]++];
          w->y = y;
          w->len = end - y;
          w->tex = texels + (int32_t)(uu >> 12);
          w->pal = render->curPalette;
          w->f = (int32_t)(uu & 0xfff);
          w->du = du;
        } else
          SPAN_CALL(span, render, x, y, uu, du, end - y);
#else
        SPAN_CALL(span, render, x, screenY, uu, du, len);
#endif
#ifdef OE_N64
        if (covBottom < 0)
          covTop = screenY;
        else if (covBottom != screenY && render->curLine >= 0)
          flatGaps = 1;
        covBottom = screenY + len;
#endif
      }
      screenY += len;
      top -= 0x40;
    }
#ifdef OE_N64
    if (covBottom >= 0 && render->curLine >= 0 && x < MAX_VIEW_W)
      coverColumn(x, covTop, covBottom);
    if ((x & 3) == 3)
      drawWallGroup(render, &group, x & ~3);
#endif
  }
#ifdef OE_N64
  if (xEnd > 0)
    drawWallGroup(render, &group, (xEnd - 1) & ~3);
#endif
  return result;
}

#ifdef OE_N64
/* n shape units at scale a in pixels, remembered in the given tables. */
static inline int spritePixels(const Render *render, int n, int a, int oneScale,
                               int16_t *pixels, uint8_t *known) {
  int p;
  if (oneScale && (unsigned)n <= 0x58 && known[n])
    return pixels[n];
  p = (rmul(n, a) / render->spriteScale) >> 1;
  if (oneScale && (unsigned)n <= 0x58 && p == (int16_t)p) {
    pixels[n] = (int16_t)p;
    known[n] = 1;
  }
  return p;
}
#define PIXELS(n) spritePixels(render, (n), a, oneScale, pixels, known)
#else
#define PIXELS(n) ((rmul((n), a) / render->spriteScale) >> 1)
#endif

/* 0x0000a384 Sprite drawn as a wall segment (billboards and wall-aligned
 * decorations): bitshape column runs scaled by 1/depth. Shapes are 0x58
 * units tall, runs stored bottom-up. Returns 1 if nothing was drawn. */
HOT_CODE int Render_rasterizeWall2(Render *render, void *segp) {
  Line *seg = segp;
  const int16_t *shape = render->shapeData;
  int result = 1;
  int dx = seg->x2 - seg->x1;
  int dAdX, dUdX, x, xEnd, frac, u, a;
  int ofs;
  int64_t texBase;
  void *span;

  if (dx <= 0)
    return 1;
#ifdef OE_N64
  if (recordSprite(render, seg, 0))
    return 0;
#endif
  render->spriteWallsDrawn++;

  dAdX = rdiv64(rlsl64(seg->y2 - seg->y1, 16), dx);
  dUdX = rdiv64(rlsl64(seg->z2 - seg->z1, 16), dx);
#ifdef OE_N64
  /* A billboard has one scale: divide once per height, not per run. */
  int16_t pixels[0x59];
  uint8_t known[0x59];
  const int oneScale = dAdX == 0;
  if (oneScale)
    memset(known, 0, sizeof(known));
#endif

  x = (seg->x1 + 0xffff) >> 16;
  xEnd = (seg->x2 + 0xffff) >> 16;
  if (render->clipX0 > x)
    x = render->clipX0;
  if (render->clipX1 < xEnd)
    xEnd = render->clipX1;
  frac = rshl(x, 16) - seg->x1;
  u = (int32_t)(rmul64(frac, dUdX) >> 16) + seg->z1;
  a = (int32_t)(rmul64(frac, dAdX) >> 16) + seg->y1;

  ofs = render->spriteMap[seg->texture].ofs;
  span = Render_setPalette(render, render->spriteMap[seg->texture].palette,
                           render->blendMode);
  /* the shape header starts with its texel offset (two halves) */
  texBase = (int32_t)((uint32_t)(uint16_t)shape[ofs] |
                      ((uint32_t)(uint16_t)shape[ofs + 1] << 16));

#ifdef OE_N64
  Runs draw;
  beginRuns(&draw, render, span);
  /* the blocks it could touch */
  uint32_t box = ~0u;
  if (hidden) {
    int top = render->clipY0, bottom = render->clipY1;
    if (oneScale && !(seg->flags & LINE_CLIP_CEIL) && a > 0 && a < 0x7fffffff / 0x58 &&
        render->spriteScale > 0) {
      int feet = render->halfH + (rmul(a, render->viewZ - (render->zOffset - 0x20)) >> 17) + 1;
      int head = feet - ((rmul(0x58, a) / render->spriteScale) >> 1) - 2;
      if (head > top)
        top = head;
      if (feet < bottom)
        bottom = feet;
    }
    if (top >= bottom)
      return 1;
    box = touchedBlocks(top, bottom);
  }
#endif
  int prevPreA = 0, prevDepth = 0, prevScale = 0;
  for (; x < xEnd; x++) {
    int preA = a, curU = u;
    int depth, scale, column;
    int du, run, viewZ, eyeOfs, floorY, ceilY;

    a += dAdX;
    u += dUdX;
#ifdef OE_N64
    const uint32_t hiddenRows = hidden ? hidden[x >> 3] : 0;
    if (!(box & ~hiddenRows))
      continue; /* the whole height is */
#endif
    depth = (preA == prevPreA) ? prevDepth : ((0x40000000 / preA) << 2);
    if (render->columnZ[x] < depth && !(render->segFlags & 2))
      continue;
    if (preA != prevPreA) {
      prevPreA = preA;
      prevDepth = depth;
      prevScale = rdiv64(rlsl64(render->spriteScale, 16), preA);
    }
    scale = prevScale;
    column = rsmulhi(scale, curU);
#ifdef OE_N64
    addColumn(&draw, render, x);
    /* An enlarged billboard repeats its columns: draw the equal ones of this
     * 64-bit group together. */
    int same = 1;
    if (oneScale && (draw.adds || draw.plain))
      while (((x + same + draw.shift) & 3) != 0 && x + same < xEnd &&
             rsmulhi(scale, u) == column &&
             (render->columnZ[x + same] >= depth || (render->segFlags & 2))) {
        u += dUdX;
        same++;
      }
#endif

    du = scale >> 3;
    run = shape[ofs + 4 + column] + ofs + 2;
    viewZ = render->viewZ;
    eyeOfs = rmul(a, viewZ - (render->zOffset - 0x20)) >> 17;
    floorY = (rmul(viewZ - render->floorZ, a) >> 17) + render->halfH;
    ceilY = (rmul(viewZ - render->ceilZ, a) >> 17) + render->halfH;

    for (;;) {
      int word = shape[run];
      int start = word & 0xff;
      int runLen, len, top, k;
      uint32_t flags;
      int64_t uu;

      if (start == SHAPE_END)
        break;
      uu = texBase + shape[run + 1];
      runLen = word >> 8;
      run += 2;
      len = PIXELS(runLen);
      flags = seg->flags;
      k = (flags & LINE_MIRROR) ? start + runLen : 0x58 - start;
      top = render->halfH - PIXELS(k) + eyeOfs;

      if (!(render->segFlags & 2)) {
        if ((flags & LINE_CLIP_CEIL) && top < ceilY)
          top = ceilY;
        if (!(render->segFlags & 1) && top + len > floorY)
          len = floorY - top;
      }
      uu = rlsl64(uu, 12);
      if (flags & LINE_MIRROR)
        uu += rmul(du, len - 1);
      if (render->clipY0 > top) {
        int d = top - render->clipY0;
        /* an upside-down sprite steps backwards; the original moved it forwards
         * here too and showed the wrong texels when the top was cut off */
        uu -= rmul((flags & LINE_MIRROR) ? -du : du, d);
        len += d;
        top = render->clipY0;
      }
      if (top + len > render->clipY1)
        len = render->clipY1 - top;
      if (len <= 0)
        continue;
      result = 0;
      BrewLight_span(render, x, top, len, a, 1);
#ifdef OE_N64
      int step = (flags & LINE_MIRROR) ? -du : du;
      if (hiddenRows) { /* cut off the ends that will be painted over */
        int end = top + len, y = top;
        if (!trimRows(hiddenRows, &y, &end))
          continue;
        uu += rmul(step, y - top);
        top = y;
        len = end - y;
      }
      drawRun(&draw, render, x, same, top, uu, step, len);
    }
    x += same - 1;
#else
      SPAN_CALL(span, render, x, top, uu, (flags & LINE_MIRROR) ? -du : du,
                len);
    }
#endif
  }
#ifdef OE_N64
  endRuns(&draw, render);
#endif
  return result;
}

#ifdef OE_N64
/* the blocks that lie inside rows [top, bottom), or stick out of the view only */
static inline uint32_t insideBlocks(const Render *render, int top, int bottom) {
  if (top > render->clipY0)
    top += 7;
  if (bottom == render->clipY1)
    bottom += 7;
  return (top >> 3) < (bottom >> 3) ? touchedBlocks(top & ~7, bottom & ~7) : 0;
}

/* Note the blocks an opaque billboard fills in fill[]. The geometry is that of
 * Render_rasterizeWall2. Returns 0 if there are none. */
static int filledBlocks(const Render *render, const SpriteRecord *s, uint32_t *fill) {
  const Line *seg = &s->seg;
  const int16_t *shape = render->shapeData + render->spriteMap[seg->texture].ofs;
  int dx = seg->x2 - seg->x1, a, x, xEnd, u, dUdX, dAdX, lastA = 0;
  int depth = 0, scale = 0, eyeOfs = 0, floorY = 0, ceilY = 0;
  uint32_t any = 0;

  dAdX = rdiv64(rlsl64(seg->y2 - seg->y1, 16), dx);
  dUdX = rdiv64(rlsl64(seg->z2 - seg->z1, 16), dx);
  x = (seg->x1 + 0xffff) >> 16;
  xEnd = (seg->x2 + 0xffff) >> 16;
  if (render->clipX0 > x)
    x = render->clipX0;
  if (render->clipX1 < xEnd)
    xEnd = render->clipX1;
  /* u and a step by rounded amounts from the first column that is drawn */
  u = (int32_t)(rmul64(rshl(x, 16) - seg->x1, dUdX) >> 16) + seg->z1;
  a = (int32_t)(rmul64(rshl(x, 16) - seg->x1, dAdX) >> 16) + seg->y1;
  u += rmul(-x & 7, dUdX);
  a += rmul(-x & 7, dAdX);
  x = (x + 7) & ~7; /* whole strips only */
  xEnd &= ~7;
  if (x >= xEnd)
    return 0;
  for (; x < xEnd; x += 8) {
    uint32_t strip = ~0u;
    for (int c = 0; c < 8; c++, u += dUdX, a += dAdX) {
      const int16_t *run;
      uint32_t column = 0;
      int b = a + dAdX; /* Render_rasterizeWall2 places the rows with the next one */
      if (!strip)
        continue;
      if (a <= 0 || b <= 0) {
        strip = 0;
        continue;
      }
      if (a != lastA) {
        lastA = a;
        depth = (0x40000000 / a) << 2;
        scale = rdiv64(rlsl64(s->spriteScale, 16), a);
        eyeOfs = rmul(b, render->viewZ - (s->zOffset - 0x20)) >> 17;
        floorY = (rmul(render->viewZ - render->floorZ, b) >> 17) + render->halfH;
        ceilY = (rmul(render->viewZ - render->ceilZ, b) >> 17) + render->halfH;
      }
      if (render->columnZ[x + c] < depth) {
        strip = 0;
        continue;
      }
      run = shape + 2 + shape[4 + rsmulhi(scale, u)];
      int bottom = -1, top = -1;
      for (; (run[0] & 0xff) != SHAPE_END; run += 2) { /* downwards */
        int len = (rmul(run[0] >> 8, b) / s->spriteScale) >> 1;
        int y = render->halfH - ((rmul(0x58 - (run[0] & 0xff), b) / s->spriteScale) >> 1) + eyeOfs;
        if ((seg->flags & LINE_CLIP_CEIL) && y < ceilY)
          y = ceilY;
        int e = y + len;
        if (e > floorY)
          e = floorY;
        if (e > render->clipY1)
          e = render->clipY1;
        if (y < render->clipY0)
          y = render->clipY0;
        if (e <= y)
          continue;
        if (y == bottom) {
          bottom = e; /* goes on where the last one ended */
        } else {
          column |= insideBlocks(render, top, bottom);
          top = y;
          bottom = e;
        }
      }
      column |= insideBlocks(render, top, bottom);
      strip &= column;
    }
    fill[x >> 3] |= strip;
    any |= strip;
  }
  return any != 0;
}

static int isLarge(const SpriteRecord *s) {
  return !s->wall && s->mode == 0 && !(s->seg.flags & LINE_MIRROR) && !(s->segFlags & 3) &&
         s->spriteScale > 0 && s->seg.y1 < 0x7fffffff / 0x58 && s->seg.y2 < 0x7fffffff / 0x58 &&
         s->seg.x2 - s->seg.x1 >= LARGE_W << 16 &&
         (int64_t)s->seg.y1 * 0x2c >= (int64_t)LARGE_H * s->spriteScale;
}

/* Let the sprites say what they draw. Returns how much of the view the large ones
 * could hide, in percent. */
static int recordSprites(Render *render) {
  Sprite *sprite;
  int area = 0;
  /* the walls are drawn after this and use some of the same variables */
  const Line seg = render->seg;
  const int zOffset = render->zOffset, spriteScale = render->spriteScale;
  const int segFlags = render->segFlags, blendMode = render->blendMode, curLine = render->curLine;
  numRecords = numLarge = 0;
  recording = 1;
  for (sprite = render->sortedSprites; sprite != NULL; sprite = sprite->sortNext) {
    render->spritesDrawn++;
    Render_drawSprite(render, sprite);
  }
  recording = 0;
  render->seg = seg;
  render->zOffset = zOffset;
  render->spriteScale = spriteScale;
  render->segFlags = segFlags;
  render->blendMode = (uint8_t)blendMode;
  render->curLine = curLine;
  if (render->viewW > MAX_VIEW_W || render->viewH > MAX_VIEW_H || render->rNoTexture ||
      (((uintptr_t)render->framebuffer >> 1) & 3) != 0)
    return 0; /* (the last: columns are drawn in groups that cross the strips) */
  for (int i = 0; i < numRecords; i++) {
    const SpriteRecord *s = &records[i];
    if (s->wall && !(s->seg.flags & LINE_NO_DEPTH))
      return 0; /* takes part in the depth test of the following ones */
    if (isLarge(s)) {
      int x1 = s->seg.x1 >> 16, x2 = s->seg.x2 >> 16, h = render->viewH;
      int64_t tall = (int64_t)s->seg.y1 * 0x2c;
      if (x1 < 0)
        x1 = 0;
      if (x2 > render->viewW)
        x2 = render->viewW;
      if (tall < (int64_t)h * s->spriteScale)
        h = (int)(tall / s->spriteScale);
      if (x2 > x1)
        area += (x2 - x1) * h;
    }
  }
  return area ? 1 + area * 100 / (render->viewW * render->viewH) : 0;
}

/* Find the blocks they hide, once the depth of the walls is known. */
static void findHidden(Render *render) {
  for (int i = numRecords - 1; i >= 0; i--) {
    SpriteRecord *s = &records[i];
    s->hidden = (int8_t)(numLarge - 1);
    if (numLarge == MAX_LARGE || !isLarge(s))
      continue;
    if (numLarge)
      memcpy(hiddenBy[numLarge], hiddenBy[numLarge - 1], sizeof(hiddenBy[0]));
    else
      memset(hiddenBy[0], 0, sizeof(hiddenBy[0]));
    if (filledBlocks(render, s, hiddenBy[numLarge]))
      numLarge++;
  }
}

HOT_CODE static void drawCollected(Render *render) {
  for (int i = 0; i < numRecords; i++) {
    SpriteRecord *s = &records[i];
    render->zOffset = s->zOffset;
    render->spriteScale = s->spriteScale;
    render->segFlags = s->segFlags;
    render->blendMode = s->mode;
    hidden = s->hidden >= 0 ? hiddenBy[s->hidden] : NULL;
    if (s->wall)
      Render_rasterizeWall(render, &s->seg);
    else
      Render_rasterizeWall2(render, &s->seg);
  }
  hidden = NULL;
}
#endif

/* Copy a map line into the temp segment used by the drawers. */
HOT_CODE static void loadSeg(Render *render, const Line *line) {
  render->seg.x1 = line->x1;
  render->seg.y1 = line->y1;
  render->seg.z1 = line->z1;
  render->seg.x2 = line->x2;
  render->seg.y2 = line->y2;
  render->seg.z2 = line->z2;
}

/* Animated wall textures: 4 frames, 256 ms each, phase-shifted per texture. */
HOT_CODE static int16_t animTexture(Render *render, int tex) {
  return (int16_t)((((uint32_t)(render->frameTime + tex * 3) >> 8) & 3) +
                   render->wallBase[tex]);
}

/* 0x0000b044 Draw the walls of a visible leaf: its static lines (moving
 * lines are skipped here), then the dynamic lines linked to the leaf. */
HOT_CODE void Render_drawLeafLines(Render *render, void *leafp) {
  Node *leaf = leafp;
  int count = (int)(leaf->args2 >> 16);
  int i;

  for (i = 0; i < count; i++) {
    int idx = (int)(leaf->args2 & 0xffff) + i;
    Line *line = &render->lines[idx];

    render->curLine = idx;
    if (line->flags & LINE_MOVING)
      continue;
    loadSeg(render, line);
    render->seg.flags = line->flags;
    render->seg.texture = animTexture(render, line->texture);
    render->blendMode = 0;
    render->segFlags = 0;
    Render_drawLine(render, &render->seg);
  }

  if (!render->rSkipDynLines && (~leaf->args1 & 0xff000000u) != 0) {
    unsigned idx;
    int drawn;

    render->f1f198 = render->wallsDrawn;
    for (idx = (leaf->args1 >> 24) & 0xff; idx != 0xff;
         idx = render->movingLines[idx].next) {
      Line *line = render->movingLines[idx].line;

      loadSeg(render, line);
      render->seg.flags = line->flags;
      render->seg.texture = animTexture(render, line->texture);
      render->blendMode = 0;
      render->segFlags = 0;
      render->curLine = (int)(line - render->lines);
      Render_drawLine(render, &render->seg);
    }
    /* walls drawn by dynamic lines are counted separately */
    drawn = render->wallsDrawn - render->f1f198;
    render->f1f198 = drawn;
    render->wallsDrawn -= drawn;
  }
}

/* Sprite sort bias by tile when it has no entity (or a non-monster one):
 * effects drawn in front of what shares their spot, decorations behind. */
static int spriteDepthBias(uint32_t info, int depth) {
  unsigned tile = info & 0xff;

  if (tile - 0xf4 < 8)
    return 0;
  if (tile == 0xeb)
    return depth - 4;
  if (tile - 0xf2 < 10 || tile == 0xdf || tile == 0xc0 || tile == 0xc6 ||
      tile == 0xff || tile == 0xec)
    return depth - 3;
  if (info & 0x40000)
    return depth + 2;
  if (tile == 0x8d)
    return depth + 1;
  if (tile == 0x84 || tile == 0x99 || tile == 0xb8)
    return depth + 3;
  if (tile == 0x95 || tile == 0x89)
    return depth - 2;
  if (tile == 0x8a)
    return depth + 2;
  return depth;
}

/* 0x0002c398 Front-to-back BSP walk from `node`: culls hidden nodes, marks the
 * columns closed by each visible leaf's walls (occluder pass), queues the
 * leaf for Render_drawLeafLines and depth-sorts its sprites (far first) into
 * Render.sortedSprites. */
void Render_walkBSP(Render *r, int node) {
  for (;;) {
    Node *n = &r->nodes[node];
    uint32_t args1;
    int count, i;
    Sprite *sp;

    if (Render_isBoxOccluded(r, (short *)n->bbox))
      return;
    r->nodesVisited++;
    args1 = n->args1;
    if ((args1 & 0x3ffff) >> 16 != 0) {
      int split = (int)(args1 & 0xffff);
      /* near child first, then continue with the far one */
      if (((args1 & 0x20000) && split < r->viewY) ||
          ((args1 & 0x10000) && split < r->viewX)) {
        Render_walkBSP(r, n->args2 & 0xffff);
        node = n->args2 >> 16;
      } else {
        Render_walkBSP(r, n->args2 >> 16);
        node = n->args2 & 0xffff;
      }
      continue;
    }

    /* leaf: link it at the head of the visible-leaf list */
    r->leavesDrawn++;
    n->visPrev = &r->leafSentinel;
    n->visNext = r->leafSentinel.visNext;
    n->visPrev->visNext = n;
    n->visNext->visPrev = n;

    count = (int)(n->args2 >> 16);
    for (i = 0; i < count; i++) {
      int idx = (int)(n->args2 & 0xffff) + i;
      Line *line = &r->lines[idx];

      r->curLine = idx;
      if (line->flags & 0x1080000)
        continue;
      r->linesDrawn++;
      loadSeg(r, line);
      r->seg.flags = line->flags | LINE_OCCLUDER;
      r->blendMode = 0;
      r->segFlags = 0;
      r->zOffset = 0x20;
      Render_drawLine(r, &r->seg);
    }

    if (!r->rSkipDynLines && (~n->args1 & 0xff000000u) != 0) {
      unsigned idx;
      for (idx = (n->args1 >> 24) & 0xff; idx != 0xff;
           idx = r->movingLines[idx].next) {
        Line *line = r->movingLines[idx].line;

        loadSeg(r, line);
        r->seg.flags = line->flags | LINE_OCCLUDER;
        r->blendMode = 0;
        r->segFlags = 0;
        r->zOffset = 0x20;
        r->curLine = (int)(line - r->lines);
        Render_drawLine(r, &r->seg);
        r->dynLinesDrawn++;
      }
    }

    for (sp = n->sprites; sp != NULL; sp = sp->nodeNext) {
      uint32_t info = sp->info;
      int depth;

      if (info & 0x800000) {
        depth = DEPTH_EMPTY;
      } else {
        Entity *ent = sp->ent;
        depth = rmul(r->viewMatrix[0], sp->x) + rmul(r->viewMatrix[1], sp->y) +
                r->viewMatrix[2];
        if (ent == NULL)
          depth = spriteDepthBias(info, depth);
        else if (ent->info & 0x40020000)
          depth += 1; /* corpses / removed */
        else if (ent->def->eType == 2)
          depth -= 1; /* live monsters */
        else
          depth = spriteDepthBias(info, depth);
      }
      sp->depth = depth;
      if (!(info & 0x8000000) && !Hw_freeView())
        sp->info =
            info |
            0x8000000; /* seen (port: by the player, not a free camera) */

      /* insertion sort, largest depth first */
      if (r->sortedSprites == NULL) {
        sp->sortNext = NULL;
        r->sortedSprites = sp;
      } else if (r->sortedSprites->depth <= depth) {
        sp->sortNext = r->sortedSprites;
        r->sortedSprites = sp;
      } else {
        Sprite *prev = r->sortedSprites;
        while (prev->sortNext != NULL && depth < prev->sortNext->depth)
          prev = prev->sortNext;
        sp->sortNext = prev->sortNext;
        prev->sortNext = sp;
      }
    }
    return;
  }
}

#ifdef OE_SCRIPT
/* "verify" in a test script: draw every view again in the original order and
 * compare the pixels. */
int N64_verify, N64_verified, N64_differ, N64_fallbacks;
static uint32_t viewSum(const Render *render) {
  uint32_t h = 2166136261u;
  for (int y = render->clipY0; y < render->clipY1; y++) {
    const uint16_t *p = Render_viewPixel((Render *)render, 0, y);
    for (int x = render->clipX0; x < render->clipX1; x++)
      h = (h ^ p[x]) * 16777619u;
  }
  return h;
}
static void N64_checkView(Render *render, const int32_t *closed, Node *sentinel) {
  uint32_t fast;
  int y0 = render->clipY0, y1 = render->clipY1;
  int walls = render->wallsDrawn, f1 = render->f1f198;
  N64_fallbacks += flatGaps;
  if (!N64_verify)
    return;
  fast = viewSum(render);
  memcpy(render->columnZ, closed, (size_t)render->viewW * sizeof(closed[0]));
  render->clipY0 = viewOpenY0;
  render->clipY1 = viewOpenY1;
  Render_drawFloorCeiling(render);
  for (Node *leaf = sentinel->visNext; leaf != sentinel; leaf = leaf->visNext)
    Render_drawLeafLines(render, leaf);
  render->clipY0 = y0;
  render->clipY1 = y1;
  render->wallsDrawn = walls;
  render->f1f198 = f1;
  N64_verified++;
  N64_differ += viewSum(render) != fast;
}
#endif

/* 0x00020218 BSP scene: walk (occluders + collection), then the visible
 * leaves' walls, then the sorted sprites; keeps the peak counters. x, y and
 * angle are unused. */
void Render_renderScene(Render *render, int x, int y, int angle) {
  Node *sentinel = &render->leafSentinel;
  Applet *app = render->app;
  Node *leaf;
  Sprite *sprite;

  render->nodesVisited = 0;
  render->leavesDrawn = 0;
  render->linesDrawn = 0;
  render->wallsDrawn = 0;
  render->spritesDrawn = 0;
  render->spriteWallsDrawn = 0;
  render->dynLinesDrawn = 0;
  render->f1f198 = 0;
  render->sortedSprites = NULL;
  sentinel->visNext = sentinel;
  sentinel->visPrev = sentinel;

  Perf_begin(PERF_WALK);
  Render_walkBSP(render, 0);
  Perf_end(PERF_WALK);

#ifdef OE_N64
  if (!render->rSkipLines) {
    /* Walls first, then the floor and ceiling only where they show: most of
     * them used to be painted over. If the walls leave a gap that a single
     * range per column cannot describe, redraw in the original order. */
    static int32_t closed[MAX_VIEW_W];
    int columns = render->viewW < MAX_VIEW_W ? render->viewW : MAX_VIEW_W;
    memcpy(closed, render->columnZ, (size_t)columns * sizeof(closed[0]));
    Render_beginGaps(render);
    int large = 0;
    Perf_begin(PERF_SPRITES);
    if (!render->rSkipSprites)
      large = recordSprites(render);
#ifdef OE_SCRIPT
    if (N64_verify)
      large = 0; /* N64_checkView compares the walls and floor alone */
#endif
    Perf_end(PERF_SPRITES);
    if (!flatGaps) {
      Perf_begin(PERF_WALLS);
      if (large > WALLS_FROM) {
        /* worth walking the walls once more: only their depth first */
        depthOnly = 1;
        for (leaf = sentinel->visNext; leaf != sentinel; leaf = leaf->visNext)
          Render_drawLeafLines(render, leaf);
        depthOnly = 0;
        findHidden(render);
        large = 0;
        memcpy(render->columnZ, closed, (size_t)columns * sizeof(closed[0]));
        render->wallsDrawn = 0;
        render->f1f198 = 0;
        hidden = numLarge ? hiddenBy[numLarge - 1] : NULL;
      }
      for (leaf = sentinel->visNext; leaf != sentinel; leaf = leaf->visNext)
        Render_drawLeafLines(render, leaf);
      hidden = NULL;
      Perf_end(PERF_WALLS);
      if (large > HIDE_FROM)
        findHidden(render);
    }
    Perf_begin(PERF_FLATS);
    if (!flatGaps)
      Render_fillGaps(render, numLarge ? hiddenBy[numLarge - 1] : NULL);
    else {
      render->clipY0 = viewOpenY0;
      render->clipY1 = viewOpenY1;
      Render_drawFloorCeiling(render);
    }
    Perf_end(PERF_FLATS);
    if (flatGaps) {
      if (render->viewW <= MAX_VIEW_W)
        memcpy(render->columnZ, closed, (size_t)columns * sizeof(closed[0]));
      render->wallsDrawn = 0;
      render->f1f198 = 0;
      Perf_begin(PERF_WALLS);
      for (leaf = sentinel->visNext; leaf != sentinel; leaf = leaf->visNext)
        Render_drawLeafLines(render, leaf);
      Perf_end(PERF_WALLS);
    }
#ifdef OE_SCRIPT
    N64_checkView(render, closed, sentinel);
#endif
  }
#else
  Perf_begin(PERF_WALLS);
  if (!render->rSkipLines)
    for (leaf = sentinel->visNext; leaf != sentinel; leaf = leaf->visNext)
      Render_drawLeafLines(render, leaf);
  Perf_end(PERF_WALLS);
#endif

  Perf_begin(PERF_SPRITES);
#ifdef OE_N64
  if (!render->rSkipSprites) {
    if (render->rSkipLines)
      recordSprites(render);
    drawCollected(render);
  }
#else
  if (!render->rSkipSprites)
    for (sprite = render->sortedSprites; sprite != NULL;
         sprite = sprite->sortNext) {
      render->spritesDrawn++;
      Render_drawSprite(render, sprite);
    }
#endif
  Perf_end(PERF_SPRITES);

  if (app->statPeakSprites < render->spritesDrawn)
    app->statPeakSprites = render->spritesDrawn;
  if (app->statPeakLines < render->linesDrawn)
    app->statPeakLines = render->linesDrawn;
  if (app->statPeakNodes < render->nodesVisited)
    app->statPeakNodes = render->nodesVisited;
}

/* 0x000204c0 Debug path (r_skipBSP): every line, then every map sprite,
 * with no culling or sorting. */
void Render_drawAll(Render *render) {
  int i;

  render->nodesVisited = 0;
  render->linesDrawn = 0;
  render->wallsDrawn = 0;
  render->spritesDrawn = 0;
  render->spriteWallsDrawn = 0;
  render->dynLinesDrawn = 0;
  render->f1f198 = 0;

  if (!render->rSkipLines)
    for (i = 0; i < render->numLines; i++) {
      Line *line = &render->lines[i];

      render->linesDrawn++;
      loadSeg(render, line);
      render->seg.texture = render->wallBase[line->texture];
      render->seg.flags = line->flags;
      render->blendMode = 0;
      render->segFlags = 0;
      render->curLine = i;
      Render_drawLine(render, &render->seg);
    }

  if (!render->rSkipSprites)
    for (i = 0; i < render->numMapSprites; i++) {
      render->spritesDrawn++;
      render->curLine = i;
      Render_drawSprite(render, &render->sprites[i]);
    }
}

/* 0x0000e93c amp * sin(2pi * (t/1000 s * freq Hz) + phase), rounded; amp
 * and freq are 16.16, phase in 1/1024 turns. Exact 64-bit fixed-point steps
 * of the original (16.16 x 16.16 product split into halves). */
int Render_sinWave(Render *render, int timeMs, int amp, int freq, int phase) {
  int64_t secs = rlsl64(timeMs, 32) / 0x3e80000; /* t / 1000 as 16.16 */
  int32_t secsLo = (int32_t)(secs & 0xffff);
  int64_t secsHi = secs >> 16;
  int32_t turns = (int32_t)(rlsl64(freq, 26) >> 16); /* freq * 1024 as 16.16 */
  int32_t turnsHi = turns >> 16;
  int32_t turnsLo = turns & 0xffff;
  int64_t hiHi = rmul64(secsHi, turnsHi);
  int64_t cross1 = rmul64(rlsl64(turnsHi, 16), secsLo) >> 16;
  int64_t cross2 = rmul64(rlsl64(secsHi, 16), turnsLo) >> 16;
  int64_t sum = cross2 + cross1 + (rmul(secsLo, turnsLo) >> 16);
  int64_t angle = (sum >> 16) + hiHi + phase;
  int idx = (int)(angle % 0x400);

  /* the original indexes with the signed remainder; never negative for the
   * (non-negative) times the game passes */
  if (idx < 0)
    idx &= 0x3ff;
  return (int32_t)((((int64_t)render->sinTable[idx] * amp >> 16) + 0x8000) >>
                   16);
}

/* 0x00010b08 Reset the per-column depth buffer. */
void Render_clearColumnZ(Render *render) {
  int x = render->viewW;
  while (--x >= 0)
    render->columnZ[x] = DEPTH_EMPTY;
}

/* 0x0001cb00 Occluder pass: close the columns covered by a projected solid
 * wall. */
void Render_occludeColumns(Render *render, void *segp) {
  const int *seg = segp;
  int x2 = seg[3];
  int x;

  if (x2 - seg[0] <= 0)
    return;
  for (x = (seg[0] + 0xffff) >> 16; x < (x2 + 0xffff) >> 16; x++)
    render->columnZ[x] = DEPTH_SOLID;
}

/* One floor/ceiling height lerp (script op LERPFLAT); returns 1 while running.
 */
static void lerpFlat(Render *render, FlatLerp *lerp, uint8_t *height) {
  int now, elapsed;

  if (lerp->duration == 0)
    return;
  now = (int)GETUPTIMEMS();
  elapsed = now - lerp->startTime;
  if (elapsed < lerp->duration) {
    int t = rshl(elapsed, 16) / rshl(lerp->duration, 8);
    *height =
        (uint8_t)(((uint32_t)rmul(rmul(t, lerp->to - lerp->from), 0x100) >>
                   16) +
                  lerp->from);
    render->lastLerpTime = now;
  } else {
    *height = (uint8_t)lerp->to;
    lerp->duration = 0;
  }
}

/* 0x00021d40 Render the 3D view from (viewX, viewY, viewZ) facing `angle`
 * (10-bit): view matrix, screen shake, floor/ceiling height lerps and wobble,
 * the drunk effect, then floors/ceilings and the scene. */
void Render_render(Render *render, int viewX, int viewY, int viewZ, int angle) {
  /* port: or from the engine's free camera (oe_idtech3freecam), as it is */
  int freeView = Hw_queryFreeView(&viewX, &viewY, &viewZ, &angle);
  int s = render->sinTable[angle & 0x3ff];
  int c = render->sinTable[(angle + 0x100) & 0x3ff];
  Canvas *canvas;
  int elapsed, shakeX, shakeY;

  Render_syncScreenDib(render);
  render->frameTime = (int32_t)GETUPTIMEMS();
  render->profStart = (int32_t)GETUPTIMEMS();

  /* the eye sits 16 units behind the player's position */
  if (!render->noViewOffset && !freeView) {
    viewX -= rshl(c, 4) >> 16;
    viewY += rshl(s, 4) >> 16;
  }
  render->viewX = viewX;
  render->viewY = viewY;
  render->viewZ = viewZ;
  render->viewAngle = angle;
  render->viewMatrix[0] = c;
  render->viewMatrix[1] = -s;
  render->viewMatrix[2] = -(rmul(viewX, c) + rmul(viewY, -s));
  render->viewMatrix[3] = s;
  render->viewMatrix[4] = c;
  render->viewMatrix[5] = -(rmul(viewX, s) + rmul(viewY, c));

  /* the view moves with the screen shake (game pixels); the clip rect keeps it
   * inside */
  canvas = render->canvas;
  shakeX = canvas->shakeX * Brew_screenScale();
  shakeY = canvas->shakeY * Brew_screenScale();
  render->framebuffer =
      (uint16_t *)(render->dib->pBmp +
                   (ptrdiff_t)render->dib->nPitch *
                       (render->viewportY + shakeY) +
                   (ptrdiff_t)(render->viewportX + shakeX) * 2);
  render->clipX0 = 0;
  render->clipY0 = 0;
  render->clipX1 = render->viewW;
  render->clipY1 = render->viewH;
  if (shakeX < 0)
    render->clipX0 = -shakeX;
  else if (shakeX > 0)
    render->clipX1 = render->viewW - shakeX;
  if (shakeY < 0)
    render->clipY0 = -shakeY;
  else if (shakeY > 0)
    render->clipY1 = render->viewH - shakeY;

  int targetPitch = 0;
  Entity *facing =
      (render->app && render->app->player) ? render->app->player->facing : NULL;
  if (facing && facing->def && facing->def->eType == 7 &&
      facing->def->eSubType == 5 &&
      Entity_distSqFrom(facing, viewX, viewY) <= 0x4000) {
    targetPitch = 55 * Brew_screenScale();
  }
  int step = 4 * Brew_screenScale();
  if (render->gayaPitch < targetPitch) {
    render->gayaPitch += step;
    if (render->gayaPitch > targetPitch)
      render->gayaPitch = targetPitch;
  } else if (render->gayaPitch > targetPitch) {
    render->gayaPitch -= step;
    if (render->gayaPitch < targetPitch)
      render->gayaPitch = targetPitch;
  }
  render->halfH = render->viewH / 2 + render->gayaPitch;

  lerpFlat(render, &render->flatLerps[0], &render->floorHeight);
  lerpFlat(render, &render->flatLerps[1], &render->ceilHeight);

  /* floor wobble (water) while no floor lerp runs */
  render->floorZ = render->floorHeight;
  render->wobbleOfs = 0;
  if (render->flatLerps[0].duration == 0 && render->wobble) {
    int w = Render_sinWave(render, (int)GETUPTIMEMS() - render->lastLerpTime,
                           0x20000, 0x5555, 0);
    render->wobbleOfs = w;
    if (w > 3)
      render->wobbleOfs = 3;
    else if (w < -3)
      render->wobbleOfs = -3;
    render->floorZ = (int16_t)((render->floorZ + render->wobbleOfs) & 0xff);
  }
  if (render->viewZ < render->floorZ)
    render->viewZ = render->floorZ;
  render->ceilZ = render->ceilHeight;

  /* drunk effect: ring 8 keeps it at 40 or more; the level eases toward the
   * target */
  if (render->app->player->ring == 8 && render->drunkTarget < 0x28)
    render->drunkTarget = 0x28;
  if (render->drunkLevel < render->drunkTarget)
    render->drunkLevel++;
  else if (render->drunkLevel > render->drunkTarget)
    render->drunkLevel--;
  if (render->drunkLevel > 0x4b)
    render->drunkLevel = 0x4b;
  if (render->drunkLevel != 0) {
    int amp, ceil;

    elapsed = (int)GETUPTIMEMS() - render->drunkStart;
    amp = (int32_t)(rlsl64(rshl(render->drunkLevel, 16), 16) / 0xa0000);
    render->drunkOfs[0] = Render_sinWave(render, elapsed, amp, 0x5555, 0xc);
    render->drunkOfs[1] = Render_sinWave(render, elapsed, amp, 0x5555, 0x7f);
    render->drunkOfs[2] = Render_sinWave(render, elapsed, amp, 0x5555, 0x181);
    render->drunkOfs[3] = Render_sinWave(render, elapsed, amp / 2, 0x5555, 0);
    render->drunkOfs[4] =
        Render_sinWave(render, elapsed, amp / 2, 0x5555, 0x13f);
    render->floorZ = (int16_t)(render->floorZ + render->drunkOfs[3]);
    ceil = rshl((uint16_t)render->ceilZ + render->drunkOfs[4], 16);
    render->ceilZ = (int16_t)(ceil >> 16);
    if ((ceil >> 16) > 0x80)
      render->ceilZ = 0x80;
  }

  if (OE_shouldSkipPresent())
    return;

  BrewLight_begin(render);
#ifdef OE_N64
  /* The view is mostly written, one column at a time: every pixel would miss the
   * 8 KB data cache and first load a line it is about to overwrite. Draw it
   * through the uncached alias instead. */
  render->framebuffer = N64_beginView(render->framebuffer, Render_pitch(render) * 2 * render->viewH);
  viewOpenY0 = render->clipY0;
  viewOpenY1 = render->clipY1;
  if (N64_letterbox > 0) {
    /* do not draw what the bars of a cutscene are going to cover */
    int top = canvas->originY + N64_letterbox - render->viewportY - shakeY;
    int bottom = canvas->originY + canvas->viewH - N64_letterbox - render->viewportY - shakeY;
    if (top > render->clipY0)
      render->clipY0 = top;
    if (bottom < render->clipY1)
      render->clipY1 = bottom;
  }
#endif
  RenderHw_beginFrame(
      render); /* port: the frame for the GPU as well (render_hw.c) */
  Render_clearColumnZ(render);
#ifdef OE_N64
  /* Render_renderScene fills the floor and ceiling after the walls */
  if (render->rSkipBSP || render->rSkipLines)
#else
  if (!Hw_fastPass()) /* port: the GPU draws them */
#endif
  {
    Perf_begin(PERF_FLATS);
    Render_drawFloorCeiling(render);
    Perf_end(PERF_FLATS);
  }
  render->profFlats = (int32_t)GETUPTIMEMS();

  if (render->rShowLines) {
    int i;
    for (i = 0; i < render->numLines; i++)
      render->lines[i].flags &= ~(uint32_t)LINE_DRAWN;
  }
  if (!render->rSkipBSP)
    Render_renderScene(render, render->viewX, render->viewY, angle);
  else
    Render_drawAll(render);

  render->profEnd = (int32_t)GETUPTIMEMS();
  elapsed = render->profEnd - render->profStart;
  if (render->app->statRenderPeak < elapsed)
    render->app->statRenderPeak =
        (int32_t)(((uint32_t)elapsed & 0xffff) |
                  (uint32_t)rshl(render->viewX >> 6, 16) |
                  (uint32_t)rshl(render->viewY >> 6, 24));
  Hw_endScene();
#ifdef OE_N64
  render->framebuffer = N64_endView(render->framebuffer);
#endif
  OE_captureRenderedWorld(render);
}
