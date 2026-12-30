#include "n64_bar.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zlib.h"

#define MINIZ_NO_STDIO
#define MINIZ_NO_TIME
#define MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_ARCHIVE_WRITING_APIS
#define MINIZ_NO_ZLIB_APIS
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"

typedef struct {
	uint16_t id, type;
	uint32_t offset, size; /* payload */
} Entry;

static FILE *bar;
static Entry *entries;
static int count;

static unsigned rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t rd32(const uint8_t *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

uLong crc32(uLong crc, const uint8_t *buf, uInt len)
{
	static uint32_t table[256];
	uint32_t c = ~(uint32_t)crc;
	if (!table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t v = i;
			for (int k = 0; k < 8; k++)
				v = (v >> 1) ^ (0xEDB88320u & -(v & 1));
			table[i] = v;
		}
	while (len--)
		c = table[(c ^ *buf++) & 0xff] ^ (c >> 8);
	return (uint32_t)~c;
}

static int read_at(uint32_t off, void *buf, size_t n)
{
	return fseek(bar, (long)off, SEEK_SET) == 0 && fread(buf, 1, n, bar) == n;
}

int RomBar_open(const char *path)
{
	uint8_t h[0x20], *head = NULL;
	uint32_t typedir, tbl, tblend, total, nent;
	unsigned ntypes;
	long len;

	RomBar_close();
	bar = fopen(path, "rb");
	if (!bar)
		return -1;
	if (fseek(bar, 0, SEEK_END) != 0 || (len = ftell(bar)) < 0x20 || !read_at(0, h, sizeof(h)))
		goto bad;
	total = (uint32_t)len;
	ntypes = rd16(h + 6);
	typedir = rd32(h + 0x08);
	tbl = rd32(h + 0x10);
	tblend = rd32(h + 0x18);
	if (tbl >= tblend || tblend > total || typedir > tblend || ntypes * 8u > tblend - typedir)
		goto bad;
	head = malloc(tblend);
	if (!head || !read_at(0, head, tblend))
		goto bad;
	nent = (tblend - tbl) / 4;
	entries = calloc(nent, sizeof(*entries));
	if (!entries)
		goto bad;
	for (unsigned k = 0; k < ntypes; k++) {
		const uint8_t *t = head + typedir + k * 8;
		unsigned type = rd16(t), first = rd16(t + 2), span = rd16(t + 4), idx = rd16(t + 6);
		if (type != 6 && type != 1)
			continue;
		for (unsigned j = 0; j <= span; j++) {
			uint32_t at = idx + j, o, e, hl = 1;
			if (at >= nent || (uint32_t)count >= nent)
				break;
			o = rd32(head + tbl + 4 * at);
			e = at + 1 < nent ? rd32(head + tbl + 4 * (at + 1)) : total;
			if (o > total - 2 || e > total || e < o)
				continue;
			if (type == 6) {
				uint8_t b[2];
				if (!read_at(o, b, 2))
					goto bad;
				hl = rd16(b);
				if (hl < 2)
					continue;
			}
			if (hl > e - o)
				continue;
			entries[count].id = (uint16_t)(first + j);
			entries[count].type = (uint16_t)type;
			entries[count].offset = o + hl;
			entries[count].size = e - o - hl;
			count++;
		}
	}
	free(head);
	return 0;
bad:
	free(head);
	RomBar_close();
	return -1;
}

void RomBar_close(void)
{
	if (bar)
		fclose(bar);
	free(entries);
	bar = NULL;
	entries = NULL;
	count = 0;
}

static const Entry *find(int id, int type)
{
	for (int i = 0; i < count; i++)
		if (entries[i].id == id && entries[i].type == type)
			return &entries[i];
	return NULL;
}

int RomBar_loadString(int id, char *buf, int n)
{
	const Entry *e = find(id, 1);
	int len;
	if (!buf || n <= 0)
		return -1;
	buf[0] = '\0';
	if (!e)
		return -1;
	len = (int)e->size < n - 1 ? (int)e->size : n - 1;
	if (len > 0 && !read_at(e->offset, buf, (size_t)len))
		len = 0;
	buf[len] = '\0';
	return len;
}

/* Offset of the deflate data after the gzip header, or 0 if malformed. */
static uint32_t gzip_body(const uint8_t *g, uint32_t n)
{
	uint32_t p = 10;
	if (g[3] & 4) {
		if (p + 2 > n)
			return 0;
		p += 2 + rd16(g + p);
	}
	for (int flag = 8; flag <= 16; flag <<= 1) /* FNAME, FCOMMENT */
		if (g[3] & flag) {
			while (p < n && g[p])
				p++;
			p++;
		}
	if (g[3] & 2)
		p += 2;
	return p + 8 < n ? p : 0;
}

uint8_t *RomBar_load(int id, size_t *size)
{
	const Entry *e = find(id, 6);
	uint8_t *src, *out;
	tinfl_decompressor *inf;
	uint32_t body, isize;
	size_t in, outn;
	tinfl_status st;

	if (!e)
		return NULL;
	src = calloc(1, e->size + 4);
	if (!src)
		return NULL;
	if (e->size && !read_at(e->offset, src, e->size)) {
		free(src);
		return NULL;
	}
	if (e->size < 18 || src[0] != 0x1f || src[1] != 0x8b) {
		if (size)
			*size = e->size;
		return src;
	}
	body = gzip_body(src, e->size);
	isize = rd32(src + e->size - 4);
	if (!body || isize > (4u << 20)) {
		free(src);
		return NULL;
	}
	out = malloc(isize + 4);
	inf = malloc(sizeof(*inf)); /* 11 KB: too big for the console's stack */
	if (!out || !inf) {
		free(src);
		free(out);
		free(inf);
		return NULL;
	}
	tinfl_init(inf);
	in = e->size - 8 - body;
	outn = isize;
	st = tinfl_decompress(inf, src + body, &in, out, out, &outn, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
	free(inf);
	free(src);
	if (st != TINFL_STATUS_DONE || outn != isize) {
		free(out);
		return NULL;
	}
	memset(out + isize, 0, 4);
	if (size)
		*size = isize;
	return out;
}
