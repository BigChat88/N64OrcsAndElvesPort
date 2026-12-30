/*
 * BREW IFileMgr / IFile for the console.
 *
 * The game keeps "Config" and "SaveData" open for random access, so each file
 * lives in RAM while the game runs; closing a file that was written packs both
 * into the SRAM image and writes it out. Other names ("testfileN" from the
 * free-space check, debug logs) exist in RAM only.
 *
 * SRAM image: "OEN64SV1", u32 crc of everything after it, then per file
 * u32 size, u32 packed size, packed bytes ("Config" first). Big-endian.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brew_shim.h"
#include "n64_save.h"
#include "zlib.h"

#define NUM_FILES 6
#define NUM_SAVED 2
#define MAX_FILE  (96 * 1024)
#define HEADER    12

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
static const char *const savedNames[NUM_SAVED] = {"Config", "SaveData"};
static uint8_t image[SAVE_SRAM_SIZE] __attribute__((aligned(16)));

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
	return !strcmp(name, savedNames[0]) || !strcmp(name, savedNames[1]);
}

static int store(void)
{
	int o = HEADER;
	memset(image, 0, sizeof(image));
	for (int i = 0; i < NUM_SAVED; i++) {
		const RamFile *f = find(savedNames[i]);
		int n = 0;
		if (o + 8 > SAVE_SRAM_SIZE)
			return 0;
		if (f && f->size)
			n = Save_pack(f->data, (int)f->size, image + o + 8, SAVE_SRAM_SIZE - o - 8);
		if (n < 0) {
			fprintf(stderr, "save: %s does not fit in SRAM\n", savedNames[i]);
			return 0;
		}
		put32(image + o, f ? f->size : 0);
		put32(image + o + 4, (uint32_t)n);
		o += 8 + n;
	}
	memcpy(image, "OEN64SV1", 8);
	put32(image + 8, (uint32_t)crc32(0, image + HEADER, SAVE_SRAM_SIZE - HEADER));
	fprintf(stderr, "save: %d of %d bytes of SRAM used\n", o, SAVE_SRAM_SIZE);
	if (!SaveHw_write(image)) {
		fprintf(stderr, "save: SRAM did not keep the data\n");
		return 0;
	}
	return 1;
}

void Save_init(void)
{
	int o = HEADER;
	for (int i = 0; i < NUM_FILES; i++)
		drop(&files[i]);
	SaveHw_read(image);
	if (memcmp(image, "OEN64SV1", 8) != 0 ||
	    get32(image + 8) != (uint32_t)crc32(0, image + HEADER, SAVE_SRAM_SIZE - HEADER))
		return; /* blank cartridge or another game's save */
	for (int i = 0; i < NUM_SAVED && o + 8 <= SAVE_SRAM_SIZE; i++) {
		uint32_t size = get32(image + o), n = get32(image + o + 4);
		RamFile *f;
		o += 8;
		if (size > MAX_FILE || n > (uint32_t)(SAVE_SRAM_SIZE - o))
			return;
		if (size) {
			f = create(savedNames[i]);
			if (!f || !grow(f, size) || Save_unpack(image + o, (int)n, f->data, (int)size) != 0) {
				if (f)
					drop(f);
				return;
			}
		}
		o += (int)n;
	}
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
	/* SRAM is rewritten when the replacement file is closed: "Config" is removed
	 * and re-created on every save, and a second write would only add wear and
	 * a window for losing the old copy. */
	if (f)
		drop(f);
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
		store();
	free(h);
}
