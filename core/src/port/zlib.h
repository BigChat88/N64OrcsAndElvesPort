/* Just the crc32() moddata.c needs; inflating is done with miniz in n64_bar.c. */
#ifndef PORT_ZLIB_H
#define PORT_ZLIB_H
#include <stdint.h>
typedef unsigned long uLong;
typedef unsigned int uInt;
uLong crc32(uLong crc, const uint8_t *buf, uInt len);
#endif
