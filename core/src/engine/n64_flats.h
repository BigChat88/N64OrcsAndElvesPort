/* Part of render_span.c in both games: rows of floor and ceiling, four pixels
 * per store. VIEW_TILES(render), from render_local.h, is the table of 32 x 32
 * floor tiles followed by that of the ceiling. */

/* 1 for tiles whose eight neighbours have the same flat (the map wraps). */
static uint8_t flatSame[0x800];

void Render_markFlats(Render *render) {
  uint16_t *const *tiles = VIEW_TILES(render);
  for (int layer = 0; layer < 0x800; layer += 0x400)
    for (int t = 0; t < 0x400; t++) {
      const uint16_t *flat = tiles[layer + t];
      int same = 1;
      for (int n = 0; n < 9 && same; n++) {
        int tx = (t + n % 3 - 1) & 0x1f, ty = ((t >> 5) + n / 3 - 1) & 0x1f;
        same = tiles[layer + ty * 32 + tx] == flat;
      }
      flatSame[layer + t] = (uint8_t)same;
    }
}

#define FLAT_INDEX() ((((uint32_t)u & 0x7ffffff) >> 22) + (((uint32_t)v >> 17) & 0x3e0))
#define FLAT_TEXEL(f) ((f)[(((uint32_t)u & 0x3fffff) >> 16) + (((uint32_t)v >> 10) & 0xfc0)])
#define FLAT_STEP() (u += du, v += dv)

HOT_CODE static void flatRun(uint16_t *dst, uint16_t *const *tiles, const uint8_t *same,
                    int u, int v, int du, int dv, int count, int perTile) {
  uint32_t step = (uint32_t)(du < 0 ? -(uint32_t)du : (uint32_t)du);
  uint32_t dvAbs = (uint32_t)(dv < 0 ? -(uint32_t)dv : (uint32_t)dv);
  int block = 64;

  for (; count > 0 && ((uintptr_t)dst & 7); count--) {
    *dst++ = FLAT_TEXEL(perTile ? tiles[FLAT_INDEX()] : tiles[0]);
    FLAT_STEP();
  }
  if (dvAbs > step)
    step = dvAbs;
  /* A block moves at most one tile, so from a tile whose neighbours look alike
   * the flat cannot change within it. Rows near the horizon step too far. */
  if (step >= 1u << 22)
    block = 0;
  while (block && step * (uint32_t)block > 1u << 22)
    block >>= 1;
  if (!perTile)
    block = 1024;

  while (count >= 4) {
    int n = block >= 4 && block < count ? block : count;
    int t = perTile ? FLAT_INDEX() : 0;
    n &= ~3;
    count -= n;
    if (block >= 4 && (!perTile || same[t])) {
      const uint16_t *flat = tiles[t];
      for (; n > 0; n -= 4) {
        uint32_t left, right;
        left = FLAT_TEXEL(flat);
        FLAT_STEP();
        left = left << 16 | FLAT_TEXEL(flat);
        FLAT_STEP();
        right = FLAT_TEXEL(flat);
        FLAT_STEP();
        right = right << 16 | FLAT_TEXEL(flat);
        FLAT_STEP();
        *(uint64_t *)(void *)dst = (uint64_t)left << 32 | right;
        dst += 4;
      }
    } else {
      for (; n > 0; n -= 4) {
        uint32_t left, right;
        left = FLAT_TEXEL(tiles[FLAT_INDEX()]);
        FLAT_STEP();
        left = left << 16 | FLAT_TEXEL(tiles[FLAT_INDEX()]);
        FLAT_STEP();
        right = FLAT_TEXEL(tiles[FLAT_INDEX()]);
        FLAT_STEP();
        right = right << 16 | FLAT_TEXEL(tiles[FLAT_INDEX()]);
        FLAT_STEP();
        *(uint64_t *)(void *)dst = (uint64_t)left << 32 | right;
        dst += 4;
      }
    }
  }
  for (; count > 0; count--) {
    *dst++ = FLAT_TEXEL(perTile ? tiles[FLAT_INDEX()] : tiles[0]);
    FLAT_STEP();
  }
}
