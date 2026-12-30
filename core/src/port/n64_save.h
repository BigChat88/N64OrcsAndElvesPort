/* The game's two save files, held in RAM and packed into 32 KB of SRAM. */
#ifndef N64_SAVE_H
#define N64_SAVE_H
#include <stddef.h>
#include <stdint.h>

#define SAVE_SRAM_SIZE 32768

/* Pack `n` bytes (long runs of zeros collapse). Returns the packed size, or -1
 * if it does not fit in cap. */
int Save_pack(const uint8_t *src, int n, uint8_t *dst, int cap);
/* Inverse. 0 ok, -1 if the data is malformed or is not exactly n bytes. */
int Save_unpack(const uint8_t *src, int len, uint8_t *dst, int n);

/* Backend, implemented over SRAM on the console and in memory in the tests. */
void SaveHw_read(uint8_t *buf);        /* SAVE_SRAM_SIZE bytes */
int SaveHw_write(const uint8_t *buf);  /* 1 if it reads back identical */

void Save_init(void);
#endif
