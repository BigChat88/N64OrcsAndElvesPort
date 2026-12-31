/*
 * BREW IFileMgr / IFile for the console.
 *
 * The first game keeps "Config" and "SaveData" (the second one "Config" and
 * "SD_0".."SD_9") open for random access, so each file
 * lives in RAM while the game runs. The main loop calls Save_flush after every
 * tick, which packs them into SRAM if one was changed: once per save, however
 * many files it touched. Other names ("testfileN" from the free-space check,
 * debug logs) exist in RAM only.
 *
 * Each 16 KB half of the SRAM holds a whole save, written in turns, so losing
 * power during a write leaves the previous one: "OEN64SV2", u32 crc of
 * everything after it, u32 sequence number, then per file u32 size, u32 packed
 * size, packed bytes ("Config" first). Big-endian. "OEN64SV1" is the format of
 * 0.3.0 and before, one image over all of the SRAM without the number; it is
 * still read, and written if a save should ever need more than half.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brew_shim.h"
#include "n64_save.h"
#include "zlib.h"

#ifdef GAME_OE2 /* the player, the start of the level and one file per level */
#define NUM_SAVED 11
#define SAVED_NAMES {"Config", "SD_0", "SD_1", "SD_2", "SD_3", "SD_4", "SD_5", "SD_6", "SD_7", "SD_8", "SD_9"}
#define MAGIC1    "OE264SV1"
#define MAGIC2    "OE264SV2"
#else
#define NUM_SAVED 2
#define SAVED_NAMES {"Config", "SaveData"}
#define MAGIC1    "OEN64SV1"
#define MAGIC2    "OEN64SV2"
#endif
#define NUM_FILES (NUM_SAVED + 4)
#define MAX_FILE  (96 * 1024)
#define HEADER    12
#define HEADER2   16
#define HALF      (SAVE_SRAM_SIZE / 2)

typedef struct {
	char name[16]; /* "" = free */
	uint8_t *data;
	uint32_t size, cap;
} RamFile;

struct IFile {
	RamFile *f;
	uint32_t pos;
	int wrote;
};

static RamFile files[NUM_FILES];
static IFileMgr fileMgr;
static const char *const savedNames[NUM_SAVED] = SAVED_NAMES;
static uint8_t image[SAVE_SRAM_SIZE] __attribute__((aligned(16)));
static int dirty;         /* RAM differs from SRAM */
static int newest = -1;   /* half with the latest save, -1 = neither */
static uint32_t sequence; /* its number */

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/* ---- packing: 0x00-0x7f = n+1 literals; 0x80-0xff hh = zero run ---- */

int Save_pack(const uint8_t *src, int n, uint8_t *dst, int cap)
{
	int i = 0, o = 0;
	while (i < n) {
		int run = 0;
		while (i + run < n && run < 0x7fff && src[i + run] == 0)
			run++;
		if (run >= 3 || (run && i + run == n)) {
			if (o + 2 > cap)
				return -1;
			dst[o++] = (uint8_t)(0x80 | (run >> 8));
			dst[o++] = (uint8_t)run;
			i += run;
		} else {
			int s = i;
			while (i < n && i - s < 128 &&
			       !(i + 2 < n && !src[i] && !src[i + 1] && !src[i + 2]))
				i++;
			if (o + 1 + (i - s) > cap)
				return -1;
			dst[o++] = (uint8_t)(i - s - 1);
			memcpy(dst + o, src + s, (size_t)(i - s));
			o += i - s;
		}
	}
	return o;
}

int Save_unpack(const uint8_t *src, int len, uint8_t *dst, int n)
{
	int i = 0, o = 0;
	while (i < len) {
		int c = src[i++], k;
		if (c & 0x80) {
			if (i >= len)
				return -1;
			k = ((c & 0x7f) << 8) | src[i++];
			if (k > n - o)
				return -1;
			memset(dst + o, 0, (size_t)k);
		} else {
			k = c + 1;
			if (k > len - i || k > n - o)
				return -1;
			memcpy(dst + o, src + i, (size_t)k);
			i += k;
		}
		o += k;
	}
	return o == n ? 0 : -1;
}

/* ---- RAM files ---- */

static RamFile *find(const char *name)
{
	for (int i = 0; i < NUM_FILES; i++)
		if (files[i].name[0] && !strcmp(files[i].name, name))
			return &files[i];
	return NULL;
}

static RamFile *create(const char *name)
{
	if (strlen(name) >= sizeof(files[0].name))
		return NULL;
	for (int i = 0; i < NUM_FILES; i++)
		if (!files[i].name[0]) {
			strcpy(files[i].name, name);
			return &files[i];
		}
	return NULL;
}

static void drop(RamFile *f)
{
	free(f->data);
	memset(f, 0, sizeof(*f));
}

static int grow(RamFile *f, uint32_t size)
{
	if (size > MAX_FILE)
		return 0;
	if (size > f->cap) {
		uint32_t cap = (size + 1023) & ~1023u;
		uint8_t *d = realloc(f->data, cap);
		if (!d)
			return 0;
		memset(d + f->cap, 0, cap - f->cap);
		f->data = d;
		f->cap = cap;
	}
	if (size > f->size)
		f->size = size;
	return 1;
}

static int is_saved(const char *name)
{
	for (int i = 0; i < NUM_SAVED; i++)
		if (!strcmp(name, savedNames[i]))
			return 1;
	return 0;
}

/* Pack both files behind the header; `end` is the size of the whole image.
 * Returns the bytes used, or 0 if they do not fit. */
static int pack_image(int header, int end)
{
	int o = header;
	memset(image, 0, sizeof(image));
	for (int i = 0; i < NUM_SAVED; i++) {
		const RamFile *f = find(savedNames[i]);
		int n = 0;
		if (o + 8 > end)
			return 0;
		if (f && f->size)
			n = Save_pack(f->data, (int)f->size, image + o + 8, end - o - 8);
		if (n < 0)
			return 0;
		put32(image + o, f ? f->size : 0);
		put32(image + o + 4, (uint32_t)n);
		o += 8 + n;
	}
	return o;
}

static int unpack_image(const uint8_t *p, int header, int end)
{
	int o = header;
	for (int i = 0; i < NUM_FILES; i++)
		drop(&files[i]);
	for (int i = 0; i < NUM_SAVED && o + 8 <= end; i++) {
		uint32_t size = get32(p + o), n = get32(p + o + 4);
		RamFile *f;
		o += 8;
		if (size > MAX_FILE || n > (uint32_t)(end - o))
			return 0;
		if (size) {
			f = create(savedNames[i]);
			if (!f || !grow(f, size) || Save_unpack(p + o, (int)n, f->data, (int)size) != 0) {
				if (f)
					drop(f);
				return 0;
			}
		}
		o += (int)n;
	}
	return 1;
}

static int valid(const uint8_t *p, const char *magic, int end)
{
	return memcmp(p, magic, 8) == 0 && get32(p + 8) == (uint32_t)crc32(0, p + HEADER, (unsigned)(end - HEADER));
}

/* Write the files out if they changed: 1 written, 0 nothing to do, -1 failed. */
int Save_flush(void)
{
	int used, at = 0, size = HALF;

	if (!dirty)
		return 0;
	dirty = 0;
	used = pack_image(HEADER2, HALF);
	if (used) {
		at = newest == 1 ? 0 : HALF; /* the older copy; a lone old-format image starts at 0 */
		memcpy(image, MAGIC2, 8);
		put32(image + HEADER, sequence + 1);
	} else { /* needs all of it */
		size = SAVE_SRAM_SIZE;
		used = pack_image(HEADER, size);
		if (!used) {
			fprintf(stderr, "save: does not fit in SRAM\n");
			return -1;
		}
		memcpy(image, MAGIC1, 8);
	}
	put32(image + 8, (uint32_t)crc32(0, image + HEADER, (unsigned)(size - HEADER)));
	fprintf(stderr, "save: %d of %d bytes used at %d\n", used, size, at);
	if (!SaveHw_write(image, at, size)) {
		fprintf(stderr, "save: SRAM did not keep the data\n");
		return -1;
	}
	if (size == HALF) {
		newest = at / HALF;
		sequence++;
	} else {
		newest = -1;
	}
	return 1;
}

void Save_init(void)
{
	int ok[2], first;

	for (int i = 0; i < NUM_FILES; i++)
		drop(&files[i]);
	dirty = 0;
	newest = -1;
	sequence = 0;
	SaveHw_read(image);
	if (valid(image, MAGIC1, SAVE_SRAM_SIZE)) { /* up to 0.3.0, or a very large save */
		unpack_image(image, HEADER, SAVE_SRAM_SIZE);
		return;
	}
	for (int i = 0; i < 2; i++)
		ok[i] = valid(image + i * HALF, MAGIC2, HALF);
	first = ok[1] && (!ok[0] || (int32_t)(get32(image + HALF + HEADER) - get32(image + HEADER)) > 0);
	for (int k = 0; k < 2; k++) {
		int i = first ^ k;
		if (ok[i] && unpack_image(image + i * HALF, HEADER2, HALF)) {
			newest = i;
			sequence = get32(image + i * HALF + HEADER);
			return;
		}
	}
	/* blank cartridge or another game's save */
}

/* ---- the BREW interface ---- */

IFileMgr *IFILEMGR_Get(void) { return &fileMgr; }

IFile *IFILEMGR_OpenFile(IFileMgr *m, const char *name, int mode)
{
	RamFile *f = find(name);
	IFile *h;
	if (mode & _OFM_CREATE) {
		if (f) { /* BREW refuses to create over an existing file */
			m->lastError = EFILEEXISTS;
			return NULL;
		}
		f = create(name);
	}
	h = f ? calloc(1, sizeof(*h)) : NULL;
	if (!h) {
		m->lastError = f || (mode & _OFM_CREATE) ? EFAILED : EFILENOEXISTS;
		return NULL;
	}
	h->f = f;
	if (mode & _OFM_APPEND)
		h->pos = f->size;
	m->lastError = SUCCESS;
	return h;
}

int IFILEMGR_Remove(IFileMgr *m, const char *name)
{
	RamFile *f = find(name);
	m->lastError = f ? SUCCESS : EFILENOEXISTS;
	if (f) {
		if (is_saved(name))
			dirty = 1;
		drop(f);
	}
	return m->lastError;
}

int IFILEMGR_Test(IFileMgr *m, const char *name)
{
	(void)m;
	return find(name) ? SUCCESS : EFILENOEXISTS;
}

int IFILEMGR_GetLastError(IFileMgr *m) { return m->lastError; }

uint32_t IFILEMGR_GetFreeSpace(IFileMgr *m, uint32_t *total)
{
	(void)m;
	if (total)
		*total = MAX_FILE;
	return MAX_FILE;
}

int32_t IFILE_Read(IFile *h, void *buf, uint32_t n)
{
	uint32_t left;
	if (!h || h->pos >= h->f->size)
		return 0;
	left = h->f->size - h->pos;
	if (n > left)
		n = left;
	memcpy(buf, h->f->data + h->pos, n);
	h->pos += n;
	return (int32_t)n;
}

uint32_t IFILE_Write(IFile *h, const void *buf, uint32_t n)
{
	if (!h)
		return 0;
	if (h->pos > MAX_FILE || n > MAX_FILE - h->pos || !grow(h->f, h->pos + n)) {
		fileMgr.lastError = EFSFULL;
		return 0;
	}
	memcpy(h->f->data + h->pos, buf, n);
	h->pos += n;
	h->wrote = 1;
	return n;
}

int32_t IFILE_Size(IFile *h) { return h ? (int32_t)h->f->size : 0; }

int IFILE_Seek(IFile *h, int seekType, int32_t pos)
{
	int64_t to;
	if (!h)
		return EFAILED;
	if (seekType == _SEEK_CURRENT && pos == 0)
		return (int)h->pos;
	to = pos;
	if (seekType == _SEEK_END)
		to += h->f->size;
	else if (seekType == _SEEK_CURRENT)
		to += h->pos;
	if (to < 0 || to > MAX_FILE)
		return EFAILED;
	h->pos = (uint32_t)to; /* a later write fills the gap with zeros */
	return SUCCESS;
}

void IFILE_Release(IFile *h)
{
	if (!h)
		return;
	if (h->wrote && is_saved(h->f->name))
		dirty = 1;
	free(h);
}
