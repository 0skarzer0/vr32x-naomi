/* vgm2raw.c IN.vgm OUT.raw : a Mega Drive VGM (YM2612 + SN76489, DAC from the data block) to raw 16-bit stereo at
 * 22050 Hz, with PicoDrive's own FM and PSG emulators and its mixing (so the music sounds as it does in the game).
 * Prints "frames LOOP_FRAME" (the loop start in output frames, -1 without loop). Built by tools/music/build_music.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/pico_int.h"
#include "pico/sound/ym2612.h"
#include "pico/sound/sn76496.h"

#define RATE 22050
#define OSC_NTSC 53693100

/* what ym2612.c / sn76496.c need from the rest of PicoDrive */
void memset32(void *dest, int c, int count) { int *p = dest; while (count--) *p++ = c; }
struct Pico Pico;
void lprintf(const char *fmt, ...) { (void) fmt; }

static unsigned char *d;
static long dlen;
static unsigned rd32(long o) { return d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (unsigned) d[o + 3] << 24; }

static FILE *out;
static long frames_out;
static double pos;            /* output frames owed (VGM 44100 Hz -> RATE) */
static int dac_now, dac_sum, dac_n;

static void render(int n)
{
	static s32 fm[2 * 4096];
	static s16 psg[2 * 4096], o[2 * 4096];
	while (n > 0) {
		int k = n > 4096 ? 4096 : n, i;
		int dac = dac_n ? dac_sum / dac_n : dac_now;
		int pan = ym2612.REGS[0x1b6];
		memset(psg, 0, sizeof(psg[0]) * 2 * k);
		SN76496Update(psg, k, 1);
		YM2612UpdateOne_(fm, k, 1, 1);
		for (i = 0; i < k; i++) {
			int l = psg[2 * i], r = psg[2 * i + 1];
			if (ym2612.dacen) {
				if (pan & 0x80) l += dac;
				if (pan & 0x40) r += dac;
			}
			l += fm[2 * i]; r += fm[2 * i + 1];
			o[2 * i] = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
			o[2 * i + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
		}
		fwrite(o, 4, k, out);
		frames_out += k;
		n -= k;
		dac_sum = dac_n = 0;
	}
}

static void wait(int samples44)
{
	int n;
	pos += samples44 * (double) RATE / 44100.0;
	n = (int) pos;
	pos -= n;
	if (n)
		render(n);
}

static void ym_write(int port, int reg, int v)
{
	YM2612Write_(port * 2, reg);
	YM2612Write_(port * 2 + 1, v);
	if (port == 0 && reg == 0x2a) {
		dac_now = ((int) v - 0x80) << DAC_SHIFT;
		dac_sum += dac_now; dac_n++;
	}
}

int main(int argc, char **argv)
{
	FILE *f;
	long i, loop_off, bank = 0, bank_len = 0, bank_pos = 0, loop_frame = -1;
	if (argc < 3) { fprintf(stderr, "uso: vgm2raw IN.vgm OUT.raw\n"); return 1; }
	f = fopen(argv[1], "rb");
	if (!f) { perror(argv[1]); return 1; }
	fseek(f, 0, SEEK_END); dlen = ftell(f); fseek(f, 0, SEEK_SET);
	d = malloc(dlen);
	if (fread(d, 1, dlen, f) != (size_t) dlen) return 1;
	fclose(f);
	if (memcmp(d, "Vgm ", 4)) { fprintf(stderr, "%s: no es VGM (descomprime el .vgz)\n", argv[1]); return 1; }
	out = fopen(argv[2], "wb");
	if (!out) { perror(argv[2]); return 1; }

	YM2612Init_(rd32(0x2c) ? rd32(0x2c) : OSC_NTSC / 7, RATE, ST_SSG);
	SN76496_init(rd32(0x0c) ? rd32(0x0c) : OSC_NTSC / 15, RATE);
	i = rd32(0x08) >= 0x150 && rd32(0x34) ? 0x34 + rd32(0x34) : 0x40;
	loop_off = rd32(0x1c) ? 0x1c + rd32(0x1c) : 0;
	while (i < dlen) {
		int c = d[i];
		if (i == loop_off)
			loop_frame = frames_out;
		if (c == 0x52 || c == 0x53) { ym_write(c - 0x52, d[i + 1], d[i + 2]); i += 3; }
		else if (c == 0x50) { SN76496Write(d[i + 1]); i += 2; }
		else if (c == 0x61) { wait(d[i + 1] | d[i + 2] << 8); i += 3; }
		else if (c == 0x62) { wait(735); i++; }
		else if (c == 0x63) { wait(882); i++; }
		else if (c >= 0x70 && c <= 0x7f) { wait((c & 15) + 1); i++; }
		else if (c >= 0x80 && c <= 0x8f) {
			if (bank_pos < bank_len)
				ym_write(0, 0x2a, d[bank + bank_pos++]);
			wait(c & 15); i++;
		}
		else if (c == 0x67) {
			long len = rd32(i + 3);
			if (d[i + 2] == 0) { bank = i + 7; bank_len = len; }
			i += 7 + len;
		}
		else if (c == 0xe0) { bank_pos = rd32(i + 1); i += 5; }
		else if (c == 0x66) break;
		else if (c == 0x4f) i += 2;
		else { fprintf(stderr, "%s: orden VGM %02x sin hacer en %lx\n", argv[1], c, i); return 1; }
	}
	fclose(out);
	printf("%ld %ld\n", frames_out, loop_frame);
	return 0;
}
