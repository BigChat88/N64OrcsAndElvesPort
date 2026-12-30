/* BREW .bar archive read piecemeal from ROM: only the index stays in RAM.
 * Plain stdio, so tests/ can build it on a PC. */
#ifndef N64_BAR_H
#define N64_BAR_H
#include <stddef.h>
#include <stdint.h>

int RomBar_open(const char *path); /* 0 ok */
void RomBar_close(void);
/* malloc'd inflated data resource plus 4 zeroed spare bytes; NULL if missing. */
uint8_t *RomBar_load(int id, size_t *size);
/* String resource (type 1). Length, or -1 if missing. */
int RomBar_loadString(int id, char *buf, int n);
#endif
