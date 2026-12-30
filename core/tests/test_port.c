/* PC tests for the parts of the port that do not touch the console. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brew_shim.h"
#include "n64_bar.h"
#include "n64_save.h"
#include "zlib.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t sram[SAVE_SRAM_SIZE];
static int sramWorks = 1;
void SaveHw_read(uint8_t *b) { memcpy(b, sram, sizeof(sram)); }
int SaveHw_write(const uint8_t *b)
{
	if (sramWorks)
		memcpy(sram, b, sizeof(sram));
	return sramWorks;
}

static void test_bar(const char *path)
{
	static const size_t sizes[6] = {0, 1, 5000, 70000, 108000, 120000};
	uint32_t want[6] = {0};
	char s[32];
	CHECK(RomBar_open("/nonexistent") != 0);
	CHECK(RomBar_open(path) == 0);
	for (int i = 0; i < 18; i++) {
		size_t n = 12345;
		uint8_t *d = RomBar_load(i < 9 ? 5000 + i : 6000 + i - 9, &n);
		CHECK(d != NULL);
		if (!d)
			continue;
		CHECK(n == sizes[i % 6]);
		CHECK(!d[n] && !d[n + 1] && !d[n + 2] && !d[n + 3]);
		if (i < 6)
			want[i] = (uint32_t)crc32(0, d, (uInt)n);
		else
			CHECK(want[i % 6] == (uint32_t)crc32(0, d, (uInt)n));
		free(d);
	}
	CHECK(RomBar_load(4999, NULL) == NULL);
	CHECK(RomBar_load(1, NULL) == NULL); /* a string id is not a data id */
	CHECK(RomBar_loadString(1, s, sizeof(s)) == 3 && !strcmp(s, "176"));
	CHECK(RomBar_loadString(2, s, sizeof(s)) == 0 && !s[0]);
	CHECK(RomBar_loadString(3, s, 4) == 3 && !strcmp(s, "Fra"));
	CHECK(RomBar_loadString(9, s, sizeof(s)) == -1);
	RomBar_close();
}

static void test_pack(void)
{
	static uint8_t a[70000], p[80000], b[70000];
	srand(7);
	for (int round = 0; round < 400; round++) {
		int n = rand() % (round % 10 ? 600 : 70000), len;
		for (int i = 0; i < n;) {
			int run = 1 + rand() % 300, zero = rand() & 1;
			while (run-- && i < n)
				a[i++] = zero ? 0 : (uint8_t)rand();
		}
		len = Save_pack(a, n, p, sizeof(p));
		CHECK(len >= 0 && Save_unpack(p, len, b, n) == 0 && !memcmp(a, b, (size_t)n));
		CHECK(len == 0 || Save_pack(a, n, p, len - 1) == -1);
		CHECK(n == 0 || Save_unpack(p, len, b, n - 1) == -1);
	}
}

static void put(const char *name, int mode, int at, const void *d, int n)
{
	IFile *f = IFILEMGR_OpenFile(IFILEMGR_Get(), name, mode);
	CHECK(f != NULL);
	CHECK(IFILE_Seek(f, _SEEK_START, at) == SUCCESS);
	CHECK(IFILE_Write(f, d, (uint32_t)n) == (uint32_t)n);
	IFILE_Release(f);
}

static void test_files(void)
{
	IFileMgr *m = IFILEMGR_Get();
	uint8_t buf[64];
	IFile *f;
	static uint8_t noise[40000];

	memset(sram, 0xff, sizeof(sram)); /* blank cartridge */
	Save_init();
	CHECK(IFILEMGR_Test(m, "Config") == EFILENOEXISTS);
	CHECK(IFILEMGR_OpenFile(m, "Config", _OFM_READ) == NULL && m->lastError == EFILENOEXISTS);
	put("Config", _OFM_CREATE, 0, "hello", 5);
	CHECK(IFILEMGR_OpenFile(m, "Config", _OFM_CREATE) == NULL && m->lastError == EFILEEXISTS);
	put("SaveData", _OFM_CREATE, 0, "A", 1);
	put("SaveData", _OFM_READWRITE, 35000, "END", 3); /* the gap reads as zeros */
	put("testfile0", _OFM_CREATE, 0, "t", 1);

	Save_init(); /* power cycle */
	CHECK(IFILEMGR_Test(m, "testfile0") == EFILENOEXISTS);
	f = IFILEMGR_OpenFile(m, "Config", _OFM_READ);
	CHECK(f && IFILE_Size(f) == 5 && IFILE_Read(f, buf, 64) == 5 && !memcmp(buf, "hello", 5));
	CHECK(IFILE_Read(f, buf, 1) == 0);
	IFILE_Release(f);
	f = IFILEMGR_OpenFile(m, "SaveData", _OFM_READ);
	CHECK(f && IFILE_Size(f) == 35003);
	CHECK(IFILE_Seek(f, _SEEK_START, 34999) == SUCCESS && IFILE_Read(f, buf, 4) == 4 && !memcmp(buf, "\0END", 4));
	CHECK(IFILE_Seek(f, _SEEK_CURRENT, 0) == 35003);
	IFILE_Release(f);

	/* a save that cannot fit leaves the previous one on the cartridge */
	for (size_t i = 0; i < sizeof(noise); i++)
		noise[i] = (uint8_t)(rand() | 1);
	put("SaveData", _OFM_READWRITE, 0, noise, sizeof(noise));
	Save_init();
	f = IFILEMGR_OpenFile(m, "SaveData", _OFM_READ);
	CHECK(f && IFILE_Size(f) == 35003);
	IFILE_Release(f);

	/* damaged SRAM is ignored */
	sram[40] ^= 1;
	Save_init();
	CHECK(IFILEMGR_Test(m, "Config") == EFILENOEXISTS);
}

int main(int argc, char **argv)
{
	CHECK((uint32_t)crc32(0, (const uint8_t *)"123456789", 9) == 0xCBF43926u);
	test_bar(argc > 1 ? argv[1] : "test.bar");
	test_pack();
	test_files();
	printf(fails ? "%d FAILED\n" : "all port tests passed\n", fails);
	return fails != 0;
}
