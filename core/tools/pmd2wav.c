/* PC tool: Qualcomm CMF/QCELP sound resource -> 8 kHz mono WAV.
 * usage: pmd2wav in.pmd out.wav  (exit 3: not a sound) */
#include <stdio.h>
#include <stdlib.h>
#include "pmd.h"

static void le(FILE *f, unsigned long v, int n)
{
	while (n--) {
		fputc((int)(v & 0xff), f);
		v >>= 8;
	}
}

int main(int argc, char **argv)
{
	FILE *f;
	unsigned char *buf;
	int16_t *pcm;
	int samples;
	long n;
	if (argc != 3 || !(f = fopen(argv[1], "rb")))
		return 2;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	rewind(f);
	buf = malloc((size_t)n + 1);
	if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n)
		return 2;
	fclose(f);
	if (Pmd_decode(buf, (size_t)n, &pcm, &samples) != 0 || samples == 0)
		return 3;
	if (!(f = fopen(argv[2], "wb")))
		return 2;
	fputs("RIFF", f);
	le(f, 36 + 2ul * samples, 4);
	fputs("WAVEfmt ", f);
	le(f, 16, 4); le(f, 1, 2); le(f, 1, 2);
	le(f, PMD_SAMPLE_RATE, 4); le(f, PMD_SAMPLE_RATE * 2, 4);
	le(f, 2, 2); le(f, 16, 2);
	fputs("data", f);
	le(f, 2ul * samples, 4);
	for (int i = 0; i < samples; i++)
		le(f, (unsigned short)pcm[i], 2);
	return fclose(f) ? 2 : 0;
}
