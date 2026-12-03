/*
 * main.c - Virtua Racing Deluxe (32X) en la NAOMI 2: el front end de KallistiOS para el núcleo de
 * VirtuaRacingDeluxeEnhanced (PicoDrive + HLE) de PokaMilkTea.
 *
 * Fase 1: PicoDrive tal cual (68000, Z80, YM2612, PSG, PWM y los dos SH-2 interpretados); su imagen (Mega Drive + 32X,
 * RGB565) se sube a una textura y el PowerVR la escala a pantalla completa. El sonido va a un stream del AICA. El mando
 * de Dreamcast (el mueble lo da con el mapa "wheel" del residente de dc2naomi) se traduce al pad de 6 botones, y el
 * volante y los pedales van en analógico con analog.c. Las medidas (tiempo por cuadro de cada parte) quedan en
 * vr_live, para leerlas desde un volcado de RAM o la Raspberry.
 */
#include <kos.h>
#include <dc/sound/stream.h>
#include <dc/spu.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "pico/pico_int.h"
#include "platform/common/input_pico.h"
#include "core.h"
#include "analog.h"
#include "hle.h"

extern int vrde_sh2_off_enable, vrde_sh2_off;
void vrde_fake_frame_end(void);

#define ROM_PATH    "/cd/VR.32X"
#define SAMPLE_RATE 22050

/* ---- medidas, en RAM (tools/live.py las lee) ---- */
struct vr_live {
	char magic[8];               /* "VRLIVE1" */
	uint32_t frames;             /* cuadros emulados */
	uint32_t vblanks;
	uint32_t emu_us, video_us, audio_us;   /* el último cuadro */
	uint32_t emu_us_avg;         /* media de los últimos 64 cuadros (x1) */
	uint32_t fps_x10;            /* cuadros emulados por segundo, x10, del último segundo */
	uint32_t sh2_off;            /* 1 mientras los SH-2 están parados (fases siguientes) */
	uint32_t buttons, joyx, rtrig, ltrig;
	uint32_t audio_under, audio_over;
	uint32_t m68k_pc, msh2_pc, ssh2_pc;
	uint32_t stage;              /* hasta dónde llegó el arranque */
	/* en carrera (SH-2 parados), medias de 64 cuadros en µs: emulación, HUD (rutina + imagen), HLE y subidas,
	 * espera al PowerVR (tiempo libre) y envío al PowerVR */
	uint32_t r_core, r_hud, r_post, r_wait, r_video, r_frames;
	uint32_t hle_us_total, hle_builds;
	/* las mismas partes sumadas en toda la carrera (µs), para comparar versiones: dividir por r_frames */
	uint32_t s_core, s_hud, s_post, s_wait, s_video;
	/* en los menús (SH-2 en marcha): cuadros y µs del cuadro entero (emulación + vídeo), para comparar versiones */
	uint32_t m_frames, s_menu;
	uint32_t m_core, m_drawn;   /* de s_menu, la emulación (núcleo); cuadros con imagen */
} vr_live __attribute__((aligned(32))) = { "VRLIVE1" };

static volatile uint32_t vblank_count;
#ifdef VR_VDP_DEBUG
uint32_t vr_vdp_regs[32];
#endif
static volatile int vr_pacing;   /* esperando al ritmo: el perfilador no cuenta esas muestras */

/* perfilador: en cada vblank, el PC y el PR interrumpidos (tools/pcprof.py los cuenta por función) */
#define PCPROF_N 8192
struct { char magic[8]; uint32_t pos; uint32_t pc[PCPROF_N][2]; } vr_pcprof = { "VRPCPRF" };
#if defined(VR_PROF_MENUS)
int vr_pcprof_race_only = 2;   /* VR_CFLAGS=-DVR_PROF_MENUS: solo con los SH-2 en marcha (menús) */
#elif defined(VR_PROF_ALL)
int vr_pcprof_race_only = 0;   /* VR_CFLAGS=-DVR_PROF_ALL: todo */
#else
int vr_pcprof_race_only = 1;   /* solo con los SH-2 parados (carrera y demo) */
#endif

#if defined(VR_PROF_MENUS) || defined(VR_PROF_ALL) || defined(VR_PROF_TMU)
/* el perfilador con su propio reloj (TMU1, 997 por segundo, desfasado del vídeo): las muestras por vblank caen
 * siempre en lo que pasa al final del cuadro (la capa del 32X, la espera del ritmo) */
#define PROF_TMU 1
#endif

#ifdef VR_PROF_CPUS
static unsigned z80_pc_now(void)
{
	return Cz80_Get_Reg(&CZ80, CZ80_PC) & 0xffff;
}
#endif

static void prof_sample(irq_context_t *c)
{
	if (c && !vr_pacing && (vr_pcprof_race_only == 0 || (vr_pcprof_race_only == 1) == (vrde_sh2_off != 0))) {
		uint32_t k = vr_pcprof.pos++ % PCPROF_N;
#ifdef VR_PROF_SH2
		/* VR_CFLAGS=-DVR_PROF_SH2: dónde están los dos SH-2 (maestro, esclavo) en vez del SH-4 */
		{
			extern SH2 *vrde_cur_sh2;   /* el que está ejecutando el intérprete (pico/32x/32x.c), o NULL */
			SH2 *cur = vrde_cur_sh2;
			vr_pcprof.pc[k][0] = cur ? (cur->pc & 0x7FFFFFFF) | (uint32_t) (cur == &ssh2) << 31 : 0xFFFFFFFF;
			vr_pcprof.pc[k][1] = c->pc;
		}
#elif defined(VR_PROF_CPUS)
		/* VR_CFLAGS=-DVR_PROF_CPUS: el PC del SH-4 y, en la otra columna, el del 68000 (bits 0-23) y el del Z80
		 * (bits 24-31: su PC >> 8) */
		vr_pcprof.pc[k][0] = c->pc;
		vr_pcprof.pc[k][1] = (SekPc & 0xffffff) | (uint32_t) (z80_pc_now() & 0xff) << 24;   /* Z80: su PC & 0xff (su código está en 0000-00FF) */
#else
		vr_pcprof.pc[k][0] = c->pc;
		vr_pcprof.pc[k][1] = c->pr;
#endif
	}
}

#ifdef PROF_TMU
static void prof_tmu_irq(irq_t code, irq_context_t *context, void *data)
{
	(void) code;
	(void) data;
	timer_clear(TMU1);
	prof_sample(context);
}
#endif

static void vblank_irq(uint32_t code, void *data)
{
	(void) code;
	(void) data;
#ifndef PROF_TMU
	prof_sample(irq_get_context());
#endif
	vblank_count++;
	vr_live.vblanks = vblank_count;
	thd_schedule(true);
}

/* ---- sonido: un stream del AICA en modo directo (store queues; la DMA de G2 no acaba en la NAOMI) ---- */
#define AFIFO 8192                 /* cuadros estéreo, potencia de 2 */
#define ASTREAM_BYTES 4096
static uint32_t afifo[AFIFO];
static volatile unsigned ahead, atail;
static snd_stream_hnd_t astream = SND_STREAM_INVALID;

/* ---- música pregrabada (MUSIC.BIN en el disco, tools/music) ----
 * La música del juego la toca el driver de sonido del 68000 (SMPS) con el FM del YM2612, que emulado cuesta ~2,5 ms
 * por cuadro. Con MUSIC.BIN, un parche del driver (music_patch_rom) avisa de cada orden y no arranca las canciones
 * ($81-$9E): suenan grabadas (IMA ADPCM, 22050 Hz estéreo, un byte por cuadro) desde el disco. Los efectos (FM $A0-$D2,
 * DAC del Z80, PSG) siguen emulados. Todo lo de la grabación va en el hilo de sonido: el juego solo deja el pedido. */
#define MUS_RING 32768                   /* bytes de ADPCM leídos por delante (1,5 s), potencia de 2 */
#define MUS_CHUNK 4096
#define MUS_STOP 0x100
#define MUS_FADE 0x200
typedef struct { uint32_t id, off, frames; int32_t loop, pl, il, pr, ir; } mus_ent_t;
static mus_ent_t mus_tab[48];
static int mus_n;
static file_t mus_fd = -1;
static volatile int mus_req = -1, mus_pause;   /* del hilo del juego: canción, MUS_STOP o MUS_FADE; juego en pausa */
static const mus_ent_t *mus_cur;               /* lo demás, solo del hilo de sonido */
static uint8_t mus_ring[MUS_RING];
static uint32_t mus_rh, mus_rt, mus_rpos, mus_dpos;
static int mus_pl, mus_il, mus_pr, mus_ir, mus_vol, mus_fade, mus_reading;
uint32_t vr_mus_log[64], vr_mus_log_n;          /* las órdenes al driver (cuadro << 8 | orden) */

static const int16_t ima_steps[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
	107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
	876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
	5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
	27086, 29794, 32767 };
static const int8_t ima_adj[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

static inline int ima_dec(int *pred, int *idx, int code)   /* el inverso de tools/music/adpcm.c */
{
	int step = ima_steps[*idx], vp = step >> 3;
	if (code & 4) vp += step;
	if (code & 2) vp += step >> 1;
	if (code & 1) vp += step >> 2;
	*pred += code & 8 ? -vp : vp;
	if (*pred > 32767) *pred = 32767;
	if (*pred < -32768) *pred = -32768;
	*idx += ima_adj[code];
	if (*idx < 0) *idx = 0;
	if (*idx > 88) *idx = 88;
	return *pred;
}

static void music_init(void)
{
	uint32_t hdr[2];
	mus_fd = fs_open("/cd/MUSIC.BIN", O_RDONLY);
	if (mus_fd < 0)
		return;
	if (fs_read(mus_fd, hdr, 8) != 8 || hdr[0] != 0x554d5256 /* "VRMU" */ || hdr[1] > 48 ||
	    fs_read(mus_fd, mus_tab, hdr[1] * sizeof(mus_ent_t)) != (ssize_t) (hdr[1] * sizeof(mus_ent_t))) {
		printf("vr: MUSIC.BIN no vale: FM emulado\n");
		fs_close(mus_fd);
		mus_fd = -1;
		return;
	}
	mus_n = hdr[1];
	printf("vr: música pregrabada, %d canciones\n", mus_n);
}

/* hilo del juego (dentro del 68000): el driver parcheado avisa de cada orden */
static void music_on_order(uint32_t id)
{
	if (id == 0x80)                         /* "nada": el driver pasa por aquí cada cuadro */
		return;
	vr_mus_log[vr_mus_log_n++ & 63] = (vr_live.frames << 8) | id;
	if (id >= 0x81 && id <= 0x9e)
		mus_req = id;
	else if (id == 0xf0)                    /* fundido corto (5 pasos cada 2 cuadros) y parar todo */
		mus_req = MUS_FADE;
	else if (id < 0x80 || (id >= 0xf3 && id != 0xfb))   /* parar todo */
		mus_req = MUS_STOP;
}

/* el driver (ROM 0x30574, "move.b #$80,$9(a6)" tras sacar la orden de la cola en d7) salta a un trozo nuestro en un
 * hueco de la ROM: avisa de la orden escribiendo d7 en $A0FFFE (pico/memory.c: vrde_music_hook) y, si es una canción,
 * la cambia por $80 (no hacer nada) */
#define MUS_HOOK_AT 0x030574
#define MUS_TRAMP   0x07f000
static void music_patch_rom(void)
{
	static const uint8_t orig[6] = { 0x1d, 0x7c, 0x00, 0x80, 0x00, 0x09 };
	static const uint8_t jsr[6] = { 0x4e, 0xb9, 0x00, 0x88 + (MUS_TRAMP >> 16), (MUS_TRAMP >> 8) & 0xff,
		MUS_TRAMP & 0xff };
	static const uint8_t tramp[28] = {
		0x1d, 0x7c, 0x00, 0x80, 0x00, 0x09,     /* move.b #$80,$9(a6)   (lo que había) */
		0x13, 0xc7, 0x00, 0xa0, 0xff, 0xfe,     /* move.b d7,$a0fffe.l  (aviso) */
		0x0c, 0x07, 0x00, 0x81,                 /* cmpi.b #$81,d7 */
		0x65, 0x08,                             /* bcs.s  rts */
		0x0c, 0x07, 0x00, 0x9f,                 /* cmpi.b #$9f,d7 */
		0x62, 0x02,                             /* bhi.s  rts */
		0x7e, 0x80,                             /* moveq  #-128,d7: la canción no se toca */
		0x4e, 0x75 };                           /* rts */
	extern void (*vrde_music_hook)(uint32_t id);
	int i;

	if (Pico.romsize < MUS_TRAMP + sizeof(tramp))
		goto nope;
	for (i = 0; i < 6; i++)
		if (Pico.rom[(MUS_HOOK_AT + i) ^ 1] != orig[i])
			goto nope;
	for (i = 0; i < (int) sizeof(tramp); i++)
		if (Pico.rom[(MUS_TRAMP + i) ^ 1] != 0xff)
			goto nope;
	for (i = 0; i < (int) sizeof(tramp); i++)
		Pico.rom[(MUS_TRAMP + i) ^ 1] = tramp[i];
	for (i = 0; i < 6; i++)
		Pico.rom[(MUS_HOOK_AT + i) ^ 1] = jsr[i];
	vrde_music_hook = music_on_order;
	return;
nope:
	printf("vr: la ROM no es la esperada: FM emulado\n");
	mus_n = 0;
}

/* Modo espejo siempre disponible: el código Game Genie RE0T-C6TG (ROM de EE. UU.: $012D06 = $4E71) cambia por un
 * NOP el "beq" que sigue a "tst.b ($FDA8).w" (el indicador de "espejo desbloqueado", que no se guarda) en la
 * pantalla de modos: a la derecha de Options sale siempre "Virtua Racing" al revés. */
#define MIRROR_AT 0x012d02
static void mirror_patch_rom(void)
{
	static const uint8_t orig[6] = { 0x4a, 0x38, 0xfd, 0xa8, 0x67, 0x48 };   /* tst.b ($FDA8).w; beq.s */
	int i;

	for (i = 0; i < 6; i++)
		if (Pico.rom[(MIRROR_AT + i) ^ 1] != orig[i]) {
			printf("vr: la ROM no es la esperada: sin modo espejo fijo\n");
			return;
		}
	Pico.rom[(MIRROR_AT + 4) ^ 1] = 0x4e;   /* nop */
	Pico.rom[(MIRROR_AT + 5) ^ 1] = 0x71;
}

/* hilo de sonido: pedidos y lectura por delante */
static void music_service(void)
{
	int r = mus_req;
	if (r >= 0) {
		mus_req = -1;
		if (r == MUS_STOP)
			mus_cur = NULL;
		else if (r == MUS_FADE)
			mus_fade = mus_cur != NULL;
		else {
			mus_cur = NULL;
			for (int i = 0; i < mus_n; i++)
				if (mus_tab[i].id == (uint32_t) r)
					mus_cur = &mus_tab[i];
			mus_rh = mus_rt = mus_rpos = mus_dpos = 0;
			mus_pl = mus_il = mus_pr = mus_ir = 0;
			mus_vol = 256;
			mus_fade = 0;
			mus_reading = mus_cur != NULL;
		}
	}
	while (mus_cur && mus_reading && MUS_RING - (mus_rh - mus_rt) >= MUS_CHUNK) {
		uint32_t n = mus_cur->frames - mus_rpos, at = mus_rh & (MUS_RING - 1);
		if (n > MUS_CHUNK) n = MUS_CHUNK;
		if (n > MUS_RING - at) n = MUS_RING - at;
		if (fs_seek(mus_fd, mus_cur->off + mus_rpos, SEEK_SET) < 0 ||
		    fs_read(mus_fd, mus_ring + at, n) != (ssize_t) n) {
			mus_reading = 0;
			break;
		}
		mus_rh += n;
		mus_rpos += n;
		if (mus_rpos >= mus_cur->frames) {
			if (mus_cur->loop >= 0)
				mus_rpos = mus_cur->loop;
			else
				mus_reading = 0;
		}
	}
}

/* hilo de sonido: suma la canción a n cuadros */
static void music_mix(int16_t *bl, int16_t *br, unsigned n)
{
	const mus_ent_t *c = mus_cur;
	if (!c || mus_pause)
		return;
	for (unsigned i = 0; i < n; i++) {
		int l, r;
		if (mus_dpos >= c->frames) {
			if (c->loop < 0) {
				mus_cur = NULL;
				return;
			}
			mus_dpos = c->loop;
			mus_pl = c->pl; mus_il = c->il; mus_pr = c->pr; mus_ir = c->ir;
		}
		if (mus_rh == mus_rt)
			return;                     /* el disco no llegó a tiempo: silencio, sin perder el sitio */
		int b = mus_ring[mus_rt++ & (MUS_RING - 1)];
		mus_dpos++;
		l = ima_dec(&mus_pl, &mus_il, b >> 4);
		r = ima_dec(&mus_pr, &mus_ir, b & 15);
		if (mus_fade && ++mus_fade % 14 == 0 && --mus_vol <= 0) {   /* ~0,16 s hasta 0, como el driver con $F0 */
			mus_cur = NULL;
			return;
		}
		if (mus_fade) {
			l = l * mus_vol >> 8;
			r = r * mus_vol >> 8;
		}
		l += bl[i]; r += br[i];
		bl[i] = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
		br[i] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
	}
}

static size_t audio_fill(snd_stream_hnd_t h, uintptr_t left, uintptr_t right, size_t req)
{
	static int16_t bl[2048] __attribute__((aligned(32))), br[2048] __attribute__((aligned(32)));
	unsigned n = req / 4, avail = ahead - atail, tail = atail, i;

	(void) h;
	if (n > 2048)
		n = 2048;
	for (i = 0; i < n; i++) {
		uint32_t v = i < avail ? afifo[(tail + i) & (AFIFO - 1)] : 0;
		bl[i] = (int16_t) (v & 0xFFFF);
		br[i] = (int16_t) (v >> 16);
	}
	if (avail < n)
		vr_live.audio_under++;
	atail = tail + (avail < n ? avail : n);
	music_mix(bl, br, n);
	spu_memload_sq(left & 0x1FFFFF, bl, n * 2);
	spu_memload_sq(right & 0x1FFFFF, br, n * 2);
	return n * 4;
}

static void *audio_thread(void *p)
{
	(void) p;
	for (;;) {
		if (mus_n)
			music_service();
		snd_stream_poll(astream);
		thd_sleep(5);
	}
	return NULL;
}

static void audio_init(void)
{
	if (snd_stream_init_ex(2, 0) < 0) {
		printf("vr: snd_stream_init_ex falló: sin sonido\n");
		return;
	}
	astream = snd_stream_alloc(NULL, ASTREAM_BYTES);
	if (astream == SND_STREAM_INVALID) {
		printf("vr: snd_stream_alloc falló: sin sonido\n");
		return;
	}
	snd_stream_set_callback_direct(astream, audio_fill);
	snd_stream_volume(astream, 255);
	snd_stream_start(astream, SAMPLE_RATE, 1);
	thd_create(true, audio_thread, NULL);
}

static void audio_push(const int16_t *samples, int frames)
{
	unsigned head = ahead, room = AFIFO - (head - atail);
	const uint32_t *src = (const uint32_t *) samples;

	if (astream == SND_STREAM_INVALID)
		return;
	if ((unsigned) frames > room) {
		vr_live.audio_over++;
		frames = room;
	}
	for (int i = 0; i < frames; i++)
		afifo[(head + i) & (AFIFO - 1)] = src[i];
	ahead = head + frames;
}

/* ---- vídeo ----
 * Fondo: la imagen de PicoDrive (core_screen, RGB565) en una textura de 512x256, a pantalla completa. Con los SH-2
 * parados (carrera y demo), PicoDrive pinta solo la capa de Mega Drive (el cielo, el fondo) y encima van los
 * polígonos del HLE (hle.c: la misma lista que harían los SH-2, en el orden en que la pintarían), cada uno con su
 * color de la paleta del 32X: en la lista opaca con z creciente (el último tapa a los anteriores, como el pintor),
 * los tramados (sombras, humo) a medias en la translúcida. Fuera de las líneas de la vista 3D (16-207 en carrera)
 * se vuelve a poner la imagen de PicoDrive por encima. */
static pvr_ptr_t screen_tex, hud_tex;
static pvr_ptr_t sky_tex;   /* el plano B (ver "el cielo"), más abajo */
static float sx, sy;

/* ---- el HUD de carrera y las franjas ----
 * El HUD lo pinta la rutina del propio maestro (vrde_run_hud, pico/32x/32x.c) en el framebuffer del 32X, y el núcleo
 * apunta qué bytes escribió (vrde_hud_mask) y en qué líneas de la vista 3D (vrde_hud_rows; la línea y empieza en el
 * byte 0x4000 + 0x200 y). Tras cada pasada se monta su imagen (ARGB1555, transparente donde no escribió) y se sube
 * con la imagen del HLE a la que pertenece. Las líneas de fuera de la vista (0-15 y 208-223: en carrera, negras con
 * prioridad, con POSITION, SPEED...) se componen enteras desde el framebuffer, por su tabla de líneas: opaco lo que
 * tiene prioridad sobre la Mega Drive o lo escribió el HUD. PicoDrive no pinta la capa del 32X con los SH-2 parados. */
#define FB_LINE(y) (0x4000 + 0x200 * (y))
#define VIEW_TOP    16
#define VIEW_BOTTOM 207
extern uint8_t vrde_hud_mask[0x20000];
extern uint8_t vrde_hud_rows[256];
static uint16_t hud_image[224][320] __attribute__((aligned(32)));
static uint8_t hud_image_rows[224], hud_dirty[224];
static uint8_t hud_row_opaque[224];   /* fila de franja entera opaca: la Mega Drive no se ve ahí */
static int hud_ready, hud_shown;
extern int vrde_hud_runs;

static void hud_clear(void)
{
	for (int y = 0; y < 224; y++)
		if (vrde_hud_rows[y]) {
			memset(&vrde_hud_mask[FB_LINE(y)], 0, 0x200);
			vrde_hud_rows[y] = 0;
		}
}

static uint16_t argb1555(uint16_t p)   /* de BGR555 del 32X */
{
	return 0x8000 | (p & 31) << 10 | ((p >> 5) & 31) << 5 | ((p >> 10) & 31);
}

/* una fila de franja (fuera de la vista) desde el framebuffer, por su tabla de líneas */
static void hud_band_row(const uint16_t *dram, const uint16_t *pal, int y)
{
	unsigned start = dram[y] * 2u;   /* la tabla de líneas, en palabras */
	int opaque = 1;
	for (int x = 0; x < 320; x++) {
		unsigned off = (start + x) & 0x1FFFF;
		uint16_t w = dram[off >> 1];
		int index = (off & 1) ? (w & 0xFF) : (w >> 8);
		uint16_t pc = pal[index];
		/* el negro de la franja (color 1) transparente: debajo va el 3D o, si no, negro (video_frame) */
		hud_image[y][x] = ((pc & 0x8000) && index != 1) || vrde_hud_mask[off] ? argb1555(pc) : 0;
		opaque &= hud_image[y][x] != 0;
	}
	hud_row_opaque[y] = opaque;
	hud_image_rows[y] = 1;
	hud_dirty[y] = 1;
}

/* ---- el HUD pegado a los bordes (sin franjas) ----
 * Sin franjas negras, lo de arriba (POSITION, TIME, LAP TIME y el cuentarrevoluciones) sube 16 líneas y lo de abajo
 * (SPEED, el nombre del circuito) baja 16: a la misma distancia del borde de la pantalla que antes del de la vista.
 * Cada gráfico se mueve entero: vrde_hud_mask guarda qué entrada de la lista del HUD escribió cada byte
 * (vrde_hud_item, pico/32x/32x.c), y su caja decide (en una carrera, filas 24-45 los textos, 57-129 y columnas
 * 11-85 el cuentarrevoluciones, 178-200 abajo). El mapa (derecha, filas ~60-190) y lo del centro (GO!, avisos) no se
 * mueven. La aguja del cuentarrevoluciones es del HLE: sube con él (hle_polygons). */
#define HUD_SHIFT 16
#ifndef VR_CAMERA_SCALE
#define VR_CAMERA_SCALE 240   /* /256: la cámara de fuera, un 6 % más cerca del coche (a petición del usuario) */
#endif
static int hud_move;   /* video_frame: la última imagen va sin franjas */

static int hud_item_shift(int y0, int y1, int x1)
{
	if (y1 <= 135 && (y0 <= 50 || x1 < 96))
		return -HUD_SHIFT;
	if (y0 >= 170)
		return HUD_SHIFT;
	return 0;
}

static void hud_compose_moved(const uint16_t *dram, const uint16_t *pal, int lines)
{
	static uint16_t bx0[256], bx1[256], by0[256], by1[256];
	int8_t shift[256];

	for (int k = 0; k < 256; k++) {
		bx0[k] = by0[k] = 0xFFFF;
		bx1[k] = by1[k] = 0;
	}
	/* la caja de cada gráfico */
	for (int y = VIEW_TOP; y <= VIEW_BOTTOM && y < lines; y++) {
		if (!vrde_hud_rows[y])
			continue;
		const uint32_t *mask4 = (const uint32_t *) &vrde_hud_mask[FB_LINE(y)];
		for (int x = 0; x < 320; x += 4) {
			if (mask4[x >> 2] == 0)
				continue;
			for (int k = x; k < x + 4; k++) {
				int item = vrde_hud_mask[FB_LINE(y) + k];
				if (!item)
					continue;
				if (k < bx0[item]) bx0[item] = k;
				if (k > bx1[item]) bx1[item] = k;
				if (y < by0[item]) by0[item] = y;
				if (y > by1[item]) by1[item] = y;
			}
		}
	}
	for (int k = 0; k < 256; k++)
		shift[k] = k >= 1 && k <= 32 && by1[k] ? hud_item_shift(by0[k], by1[k], bx1[k]) : 0;

	/* todo de nuevo: lo que había, fuera; las franjas; el HUD en su sitio nuevo */
	for (int y = 0; y < lines; y++)
		if (hud_image_rows[y]) {
			memset(hud_image[y], 0, sizeof(hud_image[y]));
			hud_image_rows[y] = 0;
			hud_dirty[y] = 1;
		}
	for (int y = 0; y < lines; y++)
		if (y < VIEW_TOP || y > VIEW_BOTTOM)
			hud_band_row(dram, pal, y);
	for (int y = VIEW_TOP; y <= VIEW_BOTTOM && y < lines; y++) {
		if (!vrde_hud_rows[y])
			continue;
		const uint32_t *mask4 = (const uint32_t *) &vrde_hud_mask[FB_LINE(y)];
		for (int x = 0; x < 320; x += 4) {
			if (mask4[x >> 2] == 0)
				continue;
			for (int k = x; k < x + 4; k++) {
				unsigned off = FB_LINE(y) + k;
				int item = vrde_hud_mask[off];
				if (!item)
					continue;
				int dy = y + shift[item];
				if (dy < 0 || dy >= lines)
					continue;
				uint16_t w = dram[off >> 1];
				hud_image[dy][k] = argb1555(pal[(off & 1) ? (w & 0xFF) : (w >> 8)]);
				hud_image_rows[dy] = 1;
				hud_dirty[dy] = 1;
			}
		}
	}
}

/* la imagen del HUD y de las franjas desde el framebuffer que acaba de escribir el maestro */
static void hud_compose(void)
{
	const uint16_t *dram = Pico32xMem->dram[msh2.p_dram == Pico32xMem->dram[1]];
	const uint16_t *pal = Pico32xMem->pal;
	int lines = core_visible_lines < 224 ? core_visible_lines : 224;

	static int border_age = 1000, was_moved;
	int borders = ++border_age >= 20;

	if (hud_move) {
		hud_compose_moved(dram, pal, lines);
		was_moved = 1;
		hud_ready = 1;
		return;
	}
	if (was_moved) {   /* vuelta al HUD en su sitio: todo de nuevo */
		for (int y = 0; y < lines; y++)
			if (hud_image_rows[y]) {
				memset(hud_image[y], 0, sizeof(hud_image[y]));
				hud_image_rows[y] = 0;
				hud_dirty[y] = 1;
			}
		was_moved = 0;
		borders = 1;
	}
	if (borders)
		border_age = 0;
	for (int y = 0; y < lines; y++) {
		if (y < VIEW_TOP || y > VIEW_BOTTOM) {
			if (!borders && !vrde_hud_rows[y])
				continue;   /* lo que dejó el juego no cambia; el HUD que escribe aquí, sí */
			hud_band_row(dram, pal, y);
			continue;
		}
		if (!vrde_hud_rows[y]) {
			if (hud_image_rows[y]) {
				memset(hud_image[y], 0, sizeof(hud_image[y]));
				hud_image_rows[y] = 0;
				hud_dirty[y] = 1;
			}
			continue;
		}
		const uint32_t *mask4 = (const uint32_t *) &vrde_hud_mask[FB_LINE(y)];
		for (int x = 0; x < 320; x += 4) {
			if (mask4[x >> 2] == 0) {   /* 4 píxeles sin HUD */
				*(uint64_t *) &hud_image[y][x] = 0;
				continue;
			}
			for (int k = x; k < x + 4; k++) {
				unsigned off = FB_LINE(y) + k;
				uint16_t c = 0;
				if (vrde_hud_mask[off]) {
					uint16_t w = dram[off >> 1];
					c = argb1555(pal[(off & 1) ? (w & 0xFF) : (w >> 8)]);
				}
				hud_image[y][k] = c;
			}
		}
		hud_image_rows[y] = 1;
		hud_dirty[y] = 1;
	}
	hud_ready = 1;
}

static void hud_upload(void)
{
	for (int y = 0; y < 224; y++)
		if (hud_dirty[y]) {
			sq_cpy((uint16_t *) hud_tex + y * 512, hud_image[y], sizeof(hud_image[y]));
			hud_dirty[y] = 0;
		}
	hud_shown = 1;
}

static void hud_quad(void)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	pvr_vertex_t v;
	float u1 = 320.0f / 512.0f, v1 = 224.0f / 256.0f;

	pvr_poly_cxt_txr(&cxt, PVR_LIST_PT_POLY, PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, 512, 256, hud_tex,
		PVR_FILTER_NONE);
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	v.argb = 0xFFFFFFFF;
	v.oargb = 0;
	v.z = 120000.0f;   /* por encima del 3D y de las franjas (100000), por debajo del contador */
	v.flags = PVR_CMD_VERTEX;
	v.x = 0;   v.y = 0;   v.u = 0;  v.v = 0;  pvr_prim(&v, sizeof(v));
	v.x = 640; v.y = 0;   v.u = u1; v.v = 0;  pvr_prim(&v, sizeof(v));
	v.x = 0;   v.y = 480; v.u = 0;  v.v = v1; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL;
	v.x = 640; v.y = 480; v.u = u1; v.v = v1; pvr_prim(&v, sizeof(v));
}                         /* de píxeles de la consola a píxeles de pantalla */

static void video_init(void)
{
	pvr_init_params_t params = {
		{ PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_32 },
		1024 * 1024, 0, 0, 0,
		/* opb_overflow_count: espacio de sobra para las listas de cada casilla de 32x32. Sin él, en la placa las
		 * casillas del horizonte (muchos polígonos pequeños) se quedaban sin sitio y perdían los últimos (la
		 * carretera), y se veía lo de debajo (bloques verdes de hierba); Flycast no tiene ese límite. Como F-Zero X. */
		3, 0
	};
	pvr_init(&params);
	pvr_set_bg_color(0, 0, 0);
	screen_tex = pvr_mem_malloc(512 * 256 * 2);
	sky_tex = pvr_mem_malloc(4096 * 64 * 2);   /* hasta 4096 celdas (el máximo del VDP) */
	hud_tex = pvr_mem_malloc(512 * 256 * 2);
}

/* las filas first..last (de la imagen visible) de la imagen de PicoDrive, a profundidad z, con las filas
 * src_first..src_last de la imagen (estiradas si son otras) */
static void screen_rows_from(int first, int last, int src_first, int src_last, float z)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	pvr_vertex_t v;
	float u1 = 320.0f / 512.0f, v0 = (core_visible_top + src_first) / 256.0f,
		v1 = (core_visible_top + src_last + 1) / 256.0f, y0 = first * sy, y1 = (last + 1) * sy;

	if (last < first)
		return;
	pvr_poly_cxt_txr(&cxt, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, 512, 256, screen_tex,
		PVR_FILTER_NONE);
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	v.argb = 0xFFFFFFFF;
	v.oargb = 0;
	v.z = z;
	v.flags = PVR_CMD_VERTEX;
	v.x = 0;   v.y = y0; v.u = 0;  v.v = v0; pvr_prim(&v, sizeof(v));
	v.x = 640; v.y = y0; v.u = u1; v.v = v0; pvr_prim(&v, sizeof(v));
	v.x = 0;   v.y = y1; v.u = 0;  v.v = v1; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL;
	v.x = 640; v.y = y1; v.u = u1; v.v = v1; pvr_prim(&v, sizeof(v));
}

static void screen_rows(int first, int last, float z)
{
	screen_rows_from(first, last, first, last, z);
}

/* ---- el cielo (plano B de la Mega Drive) con el PowerVR ----
 * En carrera la Mega Drive solo muestra el plano B (cielo y montes, scroll de pantalla entera) y el color de fondo.
 * En vez de pintarlo PicoDrive línea a línea (~17 % del tiempo), el plano entero (128x32 celdas en el juego) está en
 * una textura RGB565 que se rehace por celdas solo cuando cambian su entrada de la tabla de nombres, su tile o su
 * línea de paleta; cada imagen lo dibuja un único rectángulo con el scroll (la textura se repite). Mismos colores
 * que PicoDrive (su PXCONV RGB565 con el escalón no lineal). Si el juego usara otro modo (scroll por líneas o
 * columnas, sombra/brillo, H32, entrelazado), lo vuelve a pintar PicoDrive. */
static uint16_t sky_vram[0x8000];        /* la VRAM de la última actualización */
static uint16_t sky_nt[4096];            /* las entradas de la tabla de nombres dibujadas */
static uint16_t sky_pal[64];             /* la paleta convertida */
static int sky_valid, sky_ready;         /* textura completa; se puede dibujar con ella */
static int sky_wc, sky_hc, sky_nt_base, sky_bg;   /* celdas de ancho y alto, tabla (palabras), color de fondo */
static int sky_hs, sky_vs;               /* scroll de la imagen */
uint32_t vr_sky_cells, vr_sky_updates;

static uint16_t md_color(uint16_t c)     /* como PicoDrawUpdateHighPal, RGB565 */
{
	uint32_t t = ((c & 0x000e) << 12) | ((c & 0x00e0) << 3) | ((c & 0x0e00) >> 7);
	t |= (t >> 4) & 0x0841;
	t |= ((t ^ 0x0841) & (t >> 3 | t >> 2) & 0x0841) << 1;
	return (uint16_t) t;
}

static void sky_cell(int cx, int cy, uint16_t code)
{
	const uint16_t *pal = &sky_pal[(code >> 9) & 0x30];
	uint16_t bg = sky_pal[sky_bg];
	uint32_t addr = (code << 4) & 0x7ff0;
	int wpx = sky_wc * 8;
	for (int r = 0; r < 8; r++) {
		int tr = (code & 0x1000) ? 7 - r : r;
		uint32_t pack = PicoMem.vram[addr + tr * 2] | (uint32_t) PicoMem.vram[addr + tr * 2 + 1] << 16;
		uint16_t px[8];
		for (int i = 0; i < 8; i++) {
			int k = (code & 0x0800) ? 7 - i : i;   /* volteo horizontal */
			int sh = k < 4 ? 12 - 4 * k : 28 - 4 * (k - 4);
			int t = (pack >> sh) & 15;
			px[i] = t ? pal[t] : bg;
		}
		uint32_t *d = (uint32_t *) ((uint16_t *) sky_tex + (cy * 8 + r) * wpx + cx * 8);
		const uint32_t *sp = (const uint32_t *) px;
		d[0] = sp[0]; d[1] = sp[1]; d[2] = sp[2]; d[3] = sp[3];
	}
}

/* tras un cuadro con imagen nueva, en carrera */
static void sky_update(void)
{
	const uint8_t *reg = Pico.video.reg;
	static const int sz[4] = { 32, 64, 0, 128 };
	int wc = sz[reg[16] & 3], hc = sz[(reg[16] >> 4) & 3];
	int nt = (reg[4] & 7) << 12, bg = reg[7] & 0x3f, full = !sky_valid;
	uint8_t tile_dirty[2048], line_dirty[4] = { 0, 0, 0, 0 };

	/* lo que no se dibuja así: scroll por líneas/celdas/columnas, sombra/brillo, entrelazado, H32, pantalla apagada */
	sky_ready = 0;
	if ((reg[11] & 7) || (reg[12] & 0x0e) || (reg[12] & 0x81) != 0x81 || !(reg[1] & 0x40) ||
	    wc == 0 || hc == 0 || wc * hc > 4096 || wc * 8 > 1024 || hc * 8 > 1024) {
		sky_valid = 0;
		return;
	}
	if (wc != sky_wc || hc != sky_hc || nt != sky_nt_base || bg != sky_bg)
		full = 1;
	sky_wc = wc; sky_hc = hc; sky_nt_base = nt; sky_bg = bg;

	for (int i = 0; i < 64; i++) {
		uint16_t c = md_color(PicoMem.cram[i]);
		if (c != sky_pal[i]) {
			sky_pal[i] = c;
			line_dirty[i >> 4] = 1;
			if (i == bg) full = 1;
		}
	}
	/* qué tiles cambiaron: solo los que usa la tabla de nombres (unos cientos de 2048) */
	if (!full) {
		static uint8_t used[2048];
		memset(used, 0, sizeof(used));
		memset(tile_dirty, 0, sizeof(tile_dirty));
		for (int i = 0; i < wc * hc; i++)
			used[PicoMem.vram[(nt + i) & 0x7fff] & 0x7ff] = 1;
		for (int t = 0; t < 2048; t++)
			if (used[t]) {
				const uint32_t *a = (const uint32_t *) &PicoMem.vram[t * 16], *b = (const uint32_t *) &sky_vram[t * 16];
				if ((a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]) | (a[3] ^ b[3]) |
				    (a[4] ^ b[4]) | (a[5] ^ b[5]) | (a[6] ^ b[6]) | (a[7] ^ b[7])) {
					tile_dirty[t] = 1;
					memcpy(&sky_vram[t * 16], &PicoMem.vram[t * 16], 32);
				}
			}
	}
	for (int cy = 0; cy < hc; cy++)
		for (int cx = 0; cx < wc; cx++) {
			int i = cy * wc + cx;
			uint16_t code = PicoMem.vram[(nt + i) & 0x7fff];
			if (full || code != sky_nt[i] || tile_dirty[code & 0x7ff] || line_dirty[(code >> 13) & 3]) {
				sky_nt[i] = code;
				sky_cell(cx, cy, code);
				vr_sky_cells++;
			}
		}
	if (full)   /* (un tile que la tabla no usaba se compara contra esto la primera vez que se use) */
		memcpy(sky_vram, PicoMem.vram, sizeof(sky_vram));
	sky_hs = PicoMem.vram[((reg[13] & 0x3f) << 9) + 1] & 0x3ff;
	sky_vs = PicoMem.vsram[1] & 0x7ff;
	sky_valid = sky_ready = 1;
	vr_sky_updates++;
}

/* las filas first..last (de la imagen visible) del plano B, a profundidad z, con sus filas src_first..src_last */
static void sky_rows_from(int first, int last, int src_first, int src_last, float z)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	pvr_vertex_t v;
	float w = sky_wc * 8, h = sky_hc * 8;
	float u0 = -sky_hs / w, u1 = (320 - sky_hs) / w;
	float v0 = (src_first + sky_vs) / h, v1 = (src_last + 1 + sky_vs) / h;
	float y0 = first * sy, y1 = (last + 1) * sy;

	if (last < first)
		return;
	pvr_poly_cxt_txr(&cxt, PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, sky_wc * 8, sky_hc * 8,
		sky_tex, PVR_FILTER_NONE);
	cxt.txr.uv_clamp = PVR_UVCLAMP_NONE;   /* se repite: el plano da la vuelta */
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	v.argb = 0xFFFFFFFF;
	v.oargb = 0;
	v.z = z;
	v.flags = PVR_CMD_VERTEX;
	v.x = 0;   v.y = y0; v.u = u0; v.v = v0; pvr_prim(&v, sizeof(v));
	v.x = 640; v.y = y0; v.u = u1; v.v = v0; pvr_prim(&v, sizeof(v));
	v.x = 0;   v.y = y1; v.u = u0; v.v = v1; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL;
	v.x = 640; v.y = y1; v.u = u1; v.v = v1; pvr_prim(&v, sizeof(v));
}

#ifdef VR_SKY_CHECK
/* VR_CFLAGS=-DVR_SKY_CHECK: PicoDrive sigue pintando y cada imagen se compara con la textura, píxel a píxel, en las
 * filas que pinta (no las de las franjas opacas) */
uint32_t vr_sky_checked, vr_sky_diff, vr_sky_diff_rows;
static void sky_check(void)
{
	if (!sky_ready)
		return;
	int w = sky_wc * 8, h = sky_hc * 8;
	for (int y = 0; y < core_visible_lines && y < 224; y++) {
		if (hud_row_opaque[y] && hud_shown)
			continue;
		const uint16_t *src = core_screen + (core_visible_top + y) * CORE_SCREEN_WIDTH;
		const uint16_t *tex = (const uint16_t *) sky_tex + ((y + sky_vs) & (h - 1)) * w;
		int bad = 0;
		for (int x = 0; x < 320; x++)
			bad += src[x] != tex[(x - sky_hs) & (w - 1)];
		vr_sky_diff += bad;
		vr_sky_diff_rows += bad != 0;
		vr_sky_checked += 320;
	}
}
#endif

/* el fondo de la Mega Drive: el plano B o la imagen de PicoDrive */
static void md_rows_from(int first, int last, int src_first, int src_last, float z)
{
	if (sky_ready && vrde_sh2_off)
		sky_rows_from(first, last, src_first, src_last, z);
	else
		screen_rows_from(first, last, src_first, src_last, z);
}

static void md_rows(int first, int last, float z)
{
	md_rows_from(first, last, first, last, z);
}

static uint32_t x32_argb(int index, uint32_t alpha)
{
	uint16_t c = Pico32xMem->pal[index];   /* BGR555, bit 15 = prioridad */
	uint32_t r = (c & 31) << 3, g = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3;
	return alpha << 24 | (r | r >> 5) << 16 | (g | g >> 5) << 8 | (b | b >> 5);
}

/* Polígonos pequeños engordados medio píxel de consola. El relleno de los SH-2 (vrde src/sh2raster.c) pinta cada
 * línea con sus dos extremos incluidos y una línea de más abajo: cubre el polígono más ~medio píxel por cada lado.
 * En los grandes no se nota, pero las partículas (chispas, hierba, humo) vistas de lejos (vistas altas) miden 1-4
 * píxeles: el PowerVR, que pinta solo lo cubierto de verdad, las dejaba en rayas sueltas o no las pintaba, y las
 * planas (área 0) desaparecían. Solo los pequeños: en los grandes, engordar hace que el de delante se coma el
 * borde del de detrás (vrde, EXPAND) y cuesta CPU. */
#ifndef VR_NOEXPAND
#define SMALL_POLYGON 12.0f   /* píxeles de consola, de alto y de ancho */
#else
#define SMALL_POLYGON -1.0f   /* prueba: sin engordar (como antes) */
#endif
/* Cuánto: 1/8 del lado mayor, entre 1/8 y 1/2 píxel. Con 1/2 para todos, en la vista aérea (partículas de 1-3
 * píxeles) salían demasiado gordas y el fuego del escape se juntaba en una mancha (probado en placa). */
#define SMALL_EXPAND(size) fminf(fmaxf((size) / 8.0f, 0.125f), 0.5f)

/* el polígono convexo x, y (n vértices) movido `e` hacia fuera; devuelve los vértices de out (hasta 2n) */
static int expand_small(const float *x, const float *y, int n, float e, float *ox, float *oy)
{
	float area = 0, nx[4], ny[4];
	for (int i = 0; i < n; i++) {
		int j = (i + 1) % n;
		area += x[i] * y[j] - x[j] * y[i];
	}
	if (fabsf(area) < 0.01f) {
		/* plano (una línea o un punto): un rectángulo de 2e de grueso a lo largo de sus dos vértices más lejanos */
		int a = 0, b = 0;
		float best = -1;
		for (int i = 0; i < n; i++)
			for (int j = i + 1; j < n; j++) {
				float d = (x[j] - x[i]) * (x[j] - x[i]) + (y[j] - y[i]) * (y[j] - y[i]);
				if (d > best) { best = d; a = i; b = j; }
			}
		float len = sqrtf(best), dx = 1, dy = 0;
		if (len > 1e-3f) { dx = (x[b] - x[a]) / len; dy = (y[b] - y[a]) / len; }
		float t = fmaxf(e, 0.3f);   /* de través, al menos 0,6 de grueso: más fino, el PowerVR lo deja a trozos */
		float ux = dx * e, uy = dy * e, px = -dy * t, py = dx * t;   /* a lo largo y de través */
		ox[0] = x[a] - ux + px; oy[0] = y[a] - uy + py;
		ox[1] = x[b] + ux + px; oy[1] = y[b] + uy + py;
		ox[2] = x[b] + ux - px; oy[2] = y[b] + uy - py;
		ox[3] = x[a] - ux - px; oy[3] = y[a] - uy - py;
		return 4;
	}
	float out = area > 0 ? 1 : -1;
	for (int i = 0; i < n; i++) {   /* la normal hacia fuera de cada lado */
		int j = (i + 1) % n;
		float dx = x[j] - x[i], dy = y[j] - y[i], len = sqrtf(dx * dx + dy * dy);
		nx[i] = len > 0 ? out * dy / len : 0;
		ny[i] = len > 0 ? -out * dx / len : 0;
	}
	int m = 0;
	for (int i = 0; i < n; i++) {
		int before = (i + n - 1) % n;
		float dot = 1 + nx[before] * nx[i] + ny[before] * ny[i];
		if (dot > 0.5f) {   /* la esquina, donde se cruzan los dos lados movidos */
			ox[m] = x[i] + (nx[before] + nx[i]) * (e / dot);
			oy[m] = y[i] + (ny[before] + ny[i]) * (e / dot);
			m++;
		} else {            /* esquina aguda (o lado de longitud 0): cortada, un vértice en cada lado */
			ox[m] = x[i] + nx[before] * e; oy[m] = y[i] + ny[before] * e; m++;
			ox[m] = x[i] + nx[i] * e;      oy[m] = y[i] + ny[i] * e;      m++;
		}
	}
	return m;
}

/* los polígonos de una lista (opacos o tramados) como tiras de triángulos */
static void hle_polygons(const hle_frame_t *frame, int list, int dithered)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;

	pvr_poly_cxt_col(&cxt, list);
	cxt.gen.shading = PVR_SHADE_FLAT;
	cxt.gen.culling = PVR_CULLING_NONE;
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	for (int i = 0; i < frame->count; i++) {
		const hle_polygon_t *p = &frame->polygons[i];
		int n = p->vertex_count;
		float x[4], y[4], ex[8], ey[8], *vx = x, *vy = y;
		float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;

		if (((p->colour & 2) != 0) != dithered || p->drawn_with == HLE_EXACT_VERTICES_ONLY || n < 3)
			continue;
		uint32_t argb = x32_argb(p->colour >> 8, dithered ? 0x80 : 0xFF);
		float z = 2.0f + i;
		/* la aguja del cuentarrevoluciones (HUD del HLE, a la izquierda) sube con él sin franjas (hud_move) */
		float dy = hud_move && i >= frame->hud_first && p->hud_anchor < 0 ? -HUD_SHIFT : 0;
		for (int k = 0; k < n; k++) {   /* centro del píxel de consola, y hacia abajo */
			x[k] = 160 + p->x[k] + 0.5f;
			y[k] = 112 - p->y[k] + 0.5f + dy;
			x0 = fminf(x0, x[k]); x1 = fmaxf(x1, x[k]);
			y0 = fminf(y0, y[k]); y1 = fmaxf(y1, y[k]);
		}
		if (x1 - x0 <= SMALL_POLYGON && y1 - y0 <= SMALL_POLYGON) {
			n = expand_small(x, y, n, SMALL_EXPAND(fmaxf(x1 - x0, y1 - y0)), ex, ey);
			vx = ex;
			vy = ey;
		}
		/* el polígono convexo como tira en zigzag: 0, 1, n-1, 2, n-2... */
		for (int k = 0, lo = 1, hi = n - 1; k < n; k++) {
			int c = k == 0 ? 0 : (k & 1) ? lo++ : hi--;
			/* directo a las store queues (pvr_dr), sin la copia de pvr_prim */
			pvr_vertex_t *d = pvr_dr_target();
			d->flags = k == n - 1 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
			d->x = vx[c] * sx;
			d->y = vy[c] * sy;
			d->z = z;
			d->u = d->v = 0;
			d->argb = argb;
			d->oargb = 0;
			pvr_dr_commit(d);
		}
	}
}

#ifdef VR_FPS
/* Contador arriba a la derecha (VR_CFLAGS=-DVR_FPS), como el de F-Zero X: cuadros emulados por segundo (la
 * velocidad del juego: 60 = la de la consola), medido cada medio segundo. Verde a 59 o más, amarillo de 30 a 58,
 * rojo por debajo. */
static void fps_rect(float x0, float y0, float x1, float y1, uint32_t argb)
{
	pvr_vertex_t v;

	v.argb = argb;
	v.oargb = 0;
	/* los dígitos delante de su caja; por encima de ~2e5 el PowerVR no distingue la profundidad (probado en Flycast) */
	v.z = argb == 0xFF202020 ? 150000.0f : 160000.0f;
	v.u = v.v = 0;
	v.flags = PVR_CMD_VERTEX;
	v.x = x0; v.y = y0; pvr_prim(&v, sizeof(v));
	v.x = x1; v.y = y0; pvr_prim(&v, sizeof(v));
	v.x = x0; v.y = y1; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL;
	v.x = x1; v.y = y1; pvr_prim(&v, sizeof(v));
}

static void fps_draw(void)
{
	static const unsigned char seg[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
	static uint64_t last;
	static uint32_t last_frames, shown = 60;
	const float W = 12, H = 22, T = 3, GAP = 5, y = 12;
	uint64_t now = timer_us_gettime64();
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	int digits[3], nd = 0, n;
	float x;
	uint32_t col;

	if (last == 0) {
		last = now;
		last_frames = vr_live.frames;
	} else if (now - last >= 500000) {
		shown = (uint32_t) (((vr_live.frames - last_frames) * 1000000ull + (now - last) / 2) / (now - last));
		last = now;
		last_frames = vr_live.frames;
	}
	col = shown >= 59 ? 0xFF20FF20 : shown >= 30 ? 0xFFFFFF20 : 0xFFFF3030;
	pvr_poly_cxt_col(&cxt, PVR_LIST_OP_POLY);
	cxt.gen.culling = PVR_CULLING_NONE;
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	n = shown > 999 ? 999 : (int) shown;
	do {
		digits[nd++] = n % 10;
		n /= 10;
	} while (n > 0);
	x = 640 - 12 - nd * (W + GAP) + GAP;
	fps_rect(x - 4, y - 4, 640 - 8, y + H + 4, 0xFF202020);
	for (int d = nd - 1; d >= 0; d--, x += W + GAP) {
		unsigned m = seg[digits[d]];
		if (m & 0x01) fps_rect(x, y, x + W, y + T, col);
		if (m & 0x02) fps_rect(x + W - T, y, x + W, y + H / 2, col);
		if (m & 0x04) fps_rect(x + W - T, y + H / 2, x + W, y + H, col);
		if (m & 0x08) fps_rect(x, y + H - T, x + W, y + H, col);
		if (m & 0x10) fps_rect(x, y + H / 2, x + T, y + H, col);
		if (m & 0x20) fps_rect(x, y, x + T, y + H / 2, col);
		if (m & 0x40) fps_rect(x, y + (H - T) / 2, x + W, y + (H + T) / 2, col);
	}
}
#endif

/* Sin franjas negras (como vrde en panorámico, fills_borders): con la vista 3D completa (16-207: carrera y demo; la
 * demo la estrecha al cerrarse), el 3D, el cielo y el suelo (plano B) llegan arriba y abajo, con el HUD encima.
 * VR_CFLAGS=-DVR_KEEP_BORDERS las deja como el original. */
static int fills_borders(const hle_frame_t *frame)
{
#ifdef VR_KEEP_BORDERS
	return 0;
#else
	return frame->view_top == VIEW_TOP && frame->view_bottom == VIEW_BOTTOM;
#endif
}

#define SKY_STRETCH 64

/* las filas first..last en negro, por encima del 3D y por debajo del HUD */
static void black_rows(int first, int last)
{
	pvr_poly_cxt_t cxt;
	pvr_poly_hdr_t hdr;
	pvr_vertex_t v;

	if (last < first)
		return;
	pvr_poly_cxt_col(&cxt, PVR_LIST_OP_POLY);
	cxt.gen.culling = PVR_CULLING_NONE;
	pvr_poly_compile(&hdr, &cxt);
	pvr_prim(&hdr, sizeof(hdr));
	v.argb = 0xFF000000;
	v.oargb = 0;
	v.z = 110000.0f;
	v.u = v.v = 0;
	v.flags = PVR_CMD_VERTEX;
	v.x = 0;   v.y = first * sy;      pvr_prim(&v, sizeof(v));
	v.x = 640; v.y = first * sy;      pvr_prim(&v, sizeof(v));
	v.x = 0;   v.y = (last + 1) * sy; pvr_prim(&v, sizeof(v));
	v.flags = PVR_CMD_VERTEX_EOL;
	v.x = 640; v.y = (last + 1) * sy; pvr_prim(&v, sizeof(v));
}

static void video_frame(const hle_frame_t *frame)
{
	sx = 640.0f / 320.0f;
	sy = 480.0f / core_visible_lines;
	/* las filas de core_screen (320 de ancho) a la textura (512 de ancho), por store queues; solo si PicoDrive
	 * pintó este cuadro */
	if (!PicoIn.skipFrame)
		for (int y = 0; y < CORE_SCREEN_HEIGHT; y++)
			sq_cpy((uint16_t *) screen_tex + y * 512, core_screen + y * CORE_SCREEN_WIDTH, CORE_SCREEN_WIDTH * 2);

	pvr_scene_begin();
	pvr_list_begin(PVR_LIST_OP_POLY);
	if (frame == NULL) {
		hud_move = 0;
		screen_rows(0, core_visible_lines - 1, 1.0f);
	} else {
		hud_move = fills_borders(frame);
		if (fills_borders(frame)) {
			/* el plano B es negro encima de la vista (líneas 0-15): sus filas de cielo 16-63 estiradas a 0-63 */
			md_rows_from(0, SKY_STRETCH - 1, VIEW_TOP, SKY_STRETCH - 1, 1.0f);
			md_rows(SKY_STRETCH, core_visible_lines - 1, 1.0f);
		} else
			md_rows(0, core_visible_lines - 1, 1.0f);
		hle_polygons(frame, PVR_LIST_OP_POLY, 0);
		if (!fills_borders(frame)) {
			/* fuera de la vista 3D, la imagen de PicoDrive por encima, y las franjas negras del juego */
			md_rows(0, frame->view_top - 1, 100000.0f);
			md_rows(frame->view_bottom + 1, core_visible_lines - 1, 100000.0f);
			black_rows(0, VIEW_TOP - 1);
			black_rows(VIEW_BOTTOM + 1, core_visible_lines - 1);
		}
	}
#ifdef VR_FPS
	fps_draw();   /* siempre, también en los menús */
#endif
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_PT_POLY);
	if (frame != NULL && hud_shown)
		hud_quad();
	pvr_list_finish();
	pvr_list_begin(PVR_LIST_TR_POLY);
	if (frame != NULL)
		hle_polygons(frame, PVR_LIST_TR_POLY, 1);
	pvr_list_finish();
	pvr_scene_finish();
}

/* ---- mando: el de Dreamcast al pad de 6 botones del juego ----
 * Con el mapa "wheel" del residente: volante = stick X (y la cruceta en los topes), acelerador = gatillo R, freno =
 * gatillo L, palanca = B/A, START; con START pulsado, palanca = arriba/abajo, freno = X, acelerador = Y.
 * El juego: B acelera, A frena, X/Y/Z cambian la cámara, la cruceta mueve los menús. El volante y los pedales van
 * además en analógico (analog.c), como en el PC. */
#ifdef VR_AUTOVIEW
uint32_t vr_viewlog[128];
#endif
#ifdef VR_AUTOPAD
/* piloto automático para pruebas (VR_CFLAGS=-DVR_AUTOPAD): botones por cuadro emulado, como el guion de vrdetrace;
 * START por los menús y luego acelerar (B) con algún giro */
static uint16_t autopad(uint32_t frame)
{
	static const struct { uint32_t from, to; uint16_t buttons; } steps[] = {
#ifdef VR_AUTOVIEW
		{ 1900, 1910, 1 << GBTN_B | 1 << GBTN_Z },   /* vista aérea antes de salir a la hierba (2000-2040) */
#endif
#ifdef VR_AUTOMIRROR
		/* prueba del modo espejo: a la derecha en la pantalla de modos hasta "Virtua Racing" al revés (en Flycast
		 * algunas pulsaciones se pierden: las de 640 y 720 no llegan) y a correr en espejo */
		{ 500, 506, 1 << GBTN_START },
		{ 640, 660, 1 << GBTN_RIGHT }, { 720, 740, 1 << GBTN_RIGHT }, { 800, 820, 1 << GBTN_RIGHT },
		{ 880, 900, 1 << GBTN_RIGHT }, { 960, 980, 1 << GBTN_RIGHT }, { 1040, 1060, 1 << GBTN_RIGHT },
		{ 1120, 1140, 1 << GBTN_RIGHT },
		{ 1400, 1406, 1 << GBTN_START }, { 1600, 1606, 1 << GBTN_START }, { 1700, 1706, 1 << GBTN_START },
		{ 1800, 1806, 1 << GBTN_START }, { 2300, 0xFFFFFFFF, 1 << GBTN_B },
		{ 0, 0xFFFFFFFF, 0 },
#endif
		{ 500, 506, 1 << GBTN_START }, { 900, 906, 1 << GBTN_START }, { 1100, 1106, 1 << GBTN_START },
		{ 1200, 1206, 1 << GBTN_START },
		{ 1700, 2000, 1 << GBTN_B }, { 2000, 2040, 1 << GBTN_B | 1 << GBTN_LEFT }, { 2040, 2400, 1 << GBTN_B },
		{ 2400, 2450, 1 << GBTN_B | 1 << GBTN_RIGHT }, { 2450, 2700, 1 << GBTN_B },
#ifdef VR_AUTOVIEW
		/* prueba del cambio de vista: C y luego Y, con el acelerador pisado */
		{ 2700, 2710, 1 << GBTN_B | 1 << GBTN_C }, { 2710, 3000, 1 << GBTN_B },
		{ 3000, 3010, 1 << GBTN_B | 1 << GBTN_C }, { 3010, 3300, 1 << GBTN_B },
		{ 3300, 3310, 1 << GBTN_B | 1 << GBTN_Z }, { 3310, 3400, 1 << GBTN_B },
		/* vista aérea y a la hierba: las partículas desde arriba */
		{ 3400, 3600, 1 << GBTN_B | 1 << GBTN_LEFT }, { 3600, 0xFFFFFFFF, 1 << GBTN_B },
#else
		{ 2700, 0xFFFFFFFF, 1 << GBTN_B },
#endif
	};
	for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
		if (frame >= steps[i].from && frame < steps[i].to)
			return steps[i].buttons;
	return 0;
}
#endif

static uint16_t pad_read(void)
{
	maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
	cont_state_t *st;
	uint16_t b = 0;

	static int last_gas, last_brake;
	int gas, brake, steer;

	if (dev == NULL || (st = (cont_state_t *) maple_dev_status(dev)) == NULL)
		return 0;
	/* el mueble como un mando de Mega Drive de 3 botones (el esquema del usuario, 2026-12-02), con el mapa "wheelud"
	 * del residente (dc2naomi): volante = izquierda/derecha (analógico, y la cruceta en los topes para los menús),
	 * palanca = arriba/abajo (marchas), acelerador = B y freno = A (analógicos en carrera: gatillos R/L), START = START
	 * (al soltarlo), START con el acelerador pisado = siguiente vista. En los menús, al revés: acelerador = A (entrar),
	 * freno = B (volver). El residente manda START+acelerador como Y y START+freno como X, y mientras START está
	 * pulsado no manda los pedales: aquí se sigue con lo último que marcaban, para no soltar el acelerador al cambiar
	 * de vista. START + palanca = B/A (del mapa; no estorba).
	 * Las vistas: con el pad de 6 botones que emula PicoDrive el juego las elige directas por botón lógico ($C314 = 1:
	 * X = vista 0, C = 1, Y = 2, Z = 3; ROM 0xB7A4, tabla de botones en $FE82); solo con uno de 3 botones C las pasa
	 * en ciclo. Así que cada START+acelerador mira la vista actual ($C048) y pulsa la de la siguiente. */
	static const uint8_t view_button[4] = { GBTN_X, GBTN_C, GBTN_Y, GBTN_Z };
	static int view_held = -1;
	int race = vrde_sh2_off;
	gas = st->rtrig;
	brake = st->ltrig;
	if (st->buttons & CONT_Y) gas = last_gas;     /* (Y y X solo llegan con START pulsado) */
	if (st->buttons & CONT_X) brake = last_brake;
	last_gas = gas;
	last_brake = brake;
	if (st->buttons & CONT_A) b |= 1 << GBTN_A;
	if (st->buttons & CONT_B) b |= 1 << GBTN_B;
	if (st->buttons & CONT_Y) {
		if (view_held < 0)
			view_held = view_button[((PicoMem.ram[0xc048 ^ 1] << 8 | PicoMem.ram[0xc049 ^ 1]) + 1) & 3];
		b |= 1 << view_held;
	} else
		view_held = -1;
	if (st->buttons & CONT_C) b |= 1 << GBTN_C;
	if (st->buttons & CONT_Z) b |= 1 << GBTN_Z;
	if (st->buttons & CONT_START) b |= 1 << GBTN_START;
	if (st->buttons & CONT_DPAD_UP) b |= 1 << GBTN_UP;
	if (st->buttons & CONT_DPAD_DOWN) b |= 1 << GBTN_DOWN;
	if (st->buttons & CONT_DPAD_LEFT) b |= 1 << GBTN_LEFT;
	if (st->buttons & CONT_DPAD_RIGHT) b |= 1 << GBTN_RIGHT;
	if (gas > 64) b |= 1 << (race ? GBTN_B : GBTN_A);     /* también como botones (en los menús, A/B al revés) */
	if (brake > 64) b |= 1 << (race ? GBTN_A : GBTN_B);
	vr_live.joyx = (uint32_t) st->joyx;
	vr_live.rtrig = gas;
	vr_live.ltrig = brake;
	/* en analógico: el stick (-128..127, negativo = izquierda) y los pedales (0..255). En el modo espejo el juego
	 * cambia izquierda por derecha en la cruceta (bit 7 de $FFFDA8), pero el volante analógico de vrde (analog.c)
	 * escribe el objetivo directamente y no pasa por ahí: se invierte aquí. (La repetición guarda el valor ya
	 * invertido y se reproduce con el mismo indicador puesto, así que sigue cuadrando.) */
	steer = analog_stick_target(st->joyx * 256, 10);
	if (PicoMem.ram[0xfda8 ^ 1] & 0x80)
		steer = -steer;
	analog_set_input(steer, analog_trigger_amount(gas * 128, 8), analog_trigger_amount(brake * 128, 8));
	return b;
}

/* el HLE sigue al juego por los ganchos de COMM y DREQ del núcleo (pico.h) */
#ifdef VR_Z80LOG
/* depuración: las escrituras del 68000 en la RAM del Z80 (órdenes al driver de sonido), en un anillo */
extern void (*vrde_zram_hook)(uint32_t a, uint32_t d, uint32_t pc);
uint32_t vr_zlog[8192], vr_zlog_n;   /* cuadro << 16 | dirección, valor << 24 | pc */
static void on_zram_write(uint32_t a, uint32_t d, uint32_t pc)
{
	uint32_t i = vr_zlog_n++ & 4095;
	vr_zlog[i * 2] = (vr_live.frames << 16) | a;
	vr_zlog[i * 2 + 1] = (d << 24) | (pc & 0xffffff);
}
#endif

#ifdef VR_MUSIC_SCAN
/* depuración: pide cada canción del driver ($81-$9E) cada 300 cuadros y guarda sus primeras escrituras FM, para
 * emparejarlas con las pistas VGM (tools/music) */
extern void (*vrde_zram_hook)(uint32_t a, uint32_t d, uint32_t pc);
uint16_t vr_mscan[30][1024];
uint32_t vr_mscan_n[30];
static int mscan_cur = -1, mscan_left;
static void on_fm_scan(uint32_t a, uint32_t d, uint32_t pc)
{
	(void) pc;
	if (!(a & 0x8000) || mscan_cur < 0 || mscan_left <= 0 || vr_mscan_n[mscan_cur] >= 1024)
		return;
	vr_mscan[mscan_cur][vr_mscan_n[mscan_cur]++] = (uint16_t) (((a & 3) << 8) | (d & 0xff));
}
static void music_scan_frame(void)
{
	unsigned f = vr_live.frames;
	if (mscan_left > 0)
		mscan_left--;
	if (f >= 600 && (f - 600) % 300 == 0 && (f - 600) / 300 < 30) {
		mscan_cur = (f - 600) / 300;
		mscan_left = 240;
		PicoMem.ram[0x850a ^ 1] = 0x81 + mscan_cur;
	}
}
#endif

static void on_comm_write(int writer, unsigned int pc, unsigned int offset, unsigned int value, int size)
{
	(void) pc;
	hle_on_comm_write(writer, offset, value, size);
}

static void on_dreq_write(int is_slave, unsigned int address, unsigned int value)
{
	(void) is_slave;
	(void) value;
	if ((address & 0x1FFF) == ((HLE_SCENE_ADDRESS + HLE_SCENE_SIZE - 2) & 0x1FFF)) {
		uint64_t t = timer_us_gettime64();
		hle_on_dreq_write(address);
		vr_live.hle_us_total += (uint32_t) (timer_us_gettime64() - t);
		vr_live.hle_builds++;
	} else {
		hle_on_dreq_write(address);
	}
}

int main(int argc, char **argv)
{
	uint64_t second_start, t0, t1, t2, t3;
	uint32_t frames_this_second = 0, avg = 0;
	int md_render_next = 1;
	int menu_fs = -1, menu_skipped = 0;
	int first_frame = 1;
	uint32_t pace_vbl = vblank_count, pace_frames = 0;
	const hle_frame_t *draw_list = NULL;

	(void) argc;
	(void) argv;
	printf("vr: Virtua Racing Deluxe (vr32x-naomi), arranque\n");
	vr_live.stage = 1;
	video_init();
	vblank_handler_add(vblank_irq, NULL);
#ifdef PROF_TMU
	irq_set_handler(EXC_TMU1_TUNI1, prof_tmu_irq, NULL);
	timer_prime(TMU1, 997, 1);
	timer_start(TMU1);
#endif
	vr_live.stage = 2;
	if (core_init(ROM_PATH, SAMPLE_RATE) != 0) {
		printf("vr: no se puede cargar %s\n", ROM_PATH);
		vr_live.stage = 0xDEAD;
		for (;;)
			thd_sleep(1000);
	}
	analog_install();
	PicoIn.opt &= ~POPT_ACC_SPRITES;   /* sprites de Mega Drive sin el modo preciso (más rápido; el juego no lo necesita) */
#ifdef VR_NOSOUND
	/* prueba de velocidad: sin generar FM, PSG ni PWM (el Z80 sigue en marcha: el juego espera su respuesta) */
	PicoIn.opt &= ~(POPT_EN_FM | POPT_EN_PSG | POPT_EN_PWM);
#endif
	/* carrera y demo sin SH-2: el maestro falso (pico/32x/memory.c) y el HLE */
	vrde_sh2_off_enable = 1;
	{   /* la cámara de fuera del coche, un poco más cerca de él (hle.c, hle_camera_scale) */
		extern int hle_camera_scale;
		hle_camera_scale = VR_CAMERA_SCALE;
	}
#ifdef VR_SH2_ON
	vrde_sh2_off_enable = 0;   /* prueba: la carrera con los SH-2 */
#endif
	vrde_comm_write_hook = on_comm_write;
#ifdef VR_Z80LOG
	vrde_zram_hook = on_zram_write;
#endif
#ifdef VR_MUSIC_SCAN
	vrde_zram_hook = on_fm_scan;
#endif
	vrde_dreq_write_hook = on_dreq_write;
	vr_live.stage = 3;
	music_init();
#ifndef VR_MUSIC_SCAN
	if (mus_n)
		music_patch_rom();
#endif
	mirror_patch_rom();
	audio_init();
	vr_live.stage = 4;

	second_start = timer_us_gettime64();
	for (;;) {
		/* ritmo: como mucho un cuadro emulado por vblank de media (no correr de más cuando no se pinta). Tras
		 * un cuadro lento (uno con imagen) los rápidos recuperan hasta 4 cuadros de retraso; más, se da por
		 * perdido */
		{
			uint32_t vb = vblank_count;
			int32_t behind = (int32_t)(vb - pace_vbl) - (int32_t)pace_frames;
			if (behind > 4)
				pace_vbl += behind - 4;
			vr_pacing = 1;
			while ((int32_t)(vblank_count - pace_vbl) < (int32_t)pace_frames)
				thd_pass();
			vr_pacing = 0;
			pace_frames++;
		}
		uint16_t buttons = pad_read();
#ifdef VR_AUTOPAD
		buttons |= autopad(vr_live.frames);
#endif

		vr_live.buttons = buttons;
		t0 = timer_us_gettime64();
		/* Con los SH-2 parados, PicoDrive pinta solo la capa de Mega Drive (la del 32X la componemos nosotros: el 3D
		 * del HLE, el HUD y las franjas, hud_compose), y solo en el cuadro en que el 32X empieza a mostrar una imagen
		 * nueva (20 por segundo en carrera): así todo cambia a la vez y se ahorran dos de cada tres cuadros. */
		/* En los menús (SH-2 en marcha), igual: solo cuando el 32X acaba de cambiar de imagen (su FS), o como
		 * mucho cada 3 cuadros (lo que cambie solo en la Mega Drive llega con ese retraso). El juego muestra
		 * imágenes nuevas a 20-30 por segundo: así no se pintan dos veces las mismas. */
		if (!vrde_sh2_off)
			sky_valid = sky_ready = 0;   /* al volver a carrera, la textura entera otra vez */
		if (vrde_sh2_off)
			PicoIn.skipFrame = !md_render_next;
		else {
			int fs = Pico32xMem != NULL ? (Pico32x.vdp_regs[0x0a / 2] & P32XV_FS) : 0;
			PicoIn.skipFrame = !(fs != menu_fs || menu_skipped >= 2);
			if (PicoIn.skipFrame)
				menu_skipped++;
			else {
				menu_skipped = 0;
				menu_fs = fs;
			}
		}
		/* frame_new: este cuadro trae imagen nueva. Con el cielo en el PowerVR, PicoDrive no pinta nada en carrera */
		int frame_new = !PicoIn.skipFrame;
#ifndef VR_SKY_CHECK
		if (vrde_sh2_off && sky_ready)
			PicoIn.skipFrame = 1;
#endif
		/* y de la Mega Drive solo el plano B (el cielo): el plano A y los sprites no se ven en carrera ni en la demo
		 * (comprobado en PC en 9000 cuadros: las mismas pantallas sin ellos) */
		if (vrde_sh2_off)
			Pico.video.debug_p |= PVD_KILL_32X | PVD_KILL_A | PVD_KILL_S_LO | PVD_KILL_S_HI;
		else
			Pico.video.debug_p &= ~(PVD_KILL_32X | PVD_KILL_A | PVD_KILL_S_LO | PVD_KILL_S_HI);
#ifdef VR_MUSIC_SCAN
		music_scan_frame();
#endif
		mus_pause = mus_n && PicoMem.ram[0x8507 ^ 1];   /* el driver en pausa ($FF8507) */
#ifdef VR_AUTOVIEW
		{   /* prueba de vistas: cada 100 cuadros, la vista ($C048) y los botones lógicos pulsados ($C972) */
			extern uint32_t vr_viewlog[128];
			static uint32_t acc;
			acc |= PicoMem.ram[0xc972 ^ 1] << 8 | PicoMem.ram[0xc973 ^ 1];
			if (vr_live.frames % 100 == 0) {
				vr_viewlog[(vr_live.frames / 100) & 127] = vr_live.frames << 16 | PicoMem.ram[0xc049 ^ 1] << 12 | (acc & 0xfff);
				acc = 0;
			}
		}
#endif
		core_run_frame(buttons);
		uint64_t tc = timer_us_gettime64(), th;
		{
			int runs = vrde_hud_runs;
			hud_clear();
			vrde_fake_frame_end();          /* al acabar una escena: el HUD (vrde_run_hud) y el cambio de imagen */
			if (vrde_hud_runs != runs)
				hud_compose();
		}
		th = timer_us_gettime64();
		md_render_next = hle_on_frame_end() != NULL;
#ifdef VR_SKY_CHECK
		if (frame_new && vrde_sh2_off)
			sky_check();   /* lo que pintó PicoDrive en este cuadro, con el estado del final del anterior */
#endif
		/* el cielo del cuadro que viene: PicoDrive lo pintaría con el estado del VDP de ahora (el juego lo cambia en
		 * el vblank, que va al final del cuadro emulado) */
		if (md_render_next && vrde_sh2_off)
			sky_update();
		if (frame_new) {
			draw_list = vrde_sh2_off ? hle_shown() : NULL;
			if (hud_ready) {
				hud_upload();
				hud_ready = 0;
			}
		}
		t1 = timer_us_gettime64();
		audio_push(core_audio_samples, core_audio_frame_count);
		t2 = timer_us_gettime64();
		/* Sin imagen nueva (PicoDrive no pintó: menús y carrera) no se manda escena al PowerVR: se queda la
		 * anterior en pantalla y no se espera a que acabe. El ritmo lo pone el contador de vblanks (abajo). */
		uint64_t tw;
		if (!frame_new && !first_frame) {
			tw = timer_us_gettime64();
		} else {
			pvr_wait_ready();
			tw = timer_us_gettime64();
			video_frame(draw_list);
			first_frame = 0;
#ifdef VR_FREEZE
			/* prueba: congela la imagen en el cuadro VR_FREEZE (para comparar capturas de dos imágenes) */
			if (vr_live.frames >= VR_FREEZE && draw_list != NULL)
				for (;;) {
					pvr_wait_ready();
					video_frame(draw_list);
				}
#endif
		}
		t3 = timer_us_gettime64();
		if (vrde_sh2_off) {
#define EMA(field, v) vr_live.field = vr_live.field - vr_live.field / 64 + (uint32_t) (v)
			EMA(r_core, tc - t0);
			EMA(r_hud, th - tc);
			EMA(r_post, t1 - th);
			EMA(r_wait, tw - t2);
			EMA(r_video, t3 - tw);
			vr_live.s_core += (uint32_t) (tc - t0);
			vr_live.s_hud += (uint32_t) (th - tc);
			vr_live.s_post += (uint32_t) (t1 - th);
			vr_live.s_wait += (uint32_t) (tw - t2);
			vr_live.s_video += (uint32_t) (t3 - tw);
			vr_live.r_frames++;
#ifdef VR_VDP_DEBUG
			{   /* registros del VDP en carrera, y cuántas veces cambian la VRAM, la CRAM y el hscroll */
				extern uint32_t vr_vdp_regs[32];
				for (int i = 0; i < 24; i++) vr_vdp_regs[i] |= (uint32_t) Pico.video.reg[i] << 8 | Pico.video.reg[i];
				vr_vdp_regs[24] = PicoMem.vsram[0] | PicoMem.vsram[1] << 16;
			}
#endif
		}		else if (vr_live.frames > 600) {   /* sin los logos del arranque */
			vr_live.m_frames++;
			vr_live.s_menu += (uint32_t) (t3 - t0);
			vr_live.m_core += (uint32_t) (tc - t0);
			vr_live.m_drawn += frame_new;
		}

		vr_live.emu_us = (uint32_t) (t1 - t0);
		vr_live.audio_us = (uint32_t) (t2 - t1);
		vr_live.video_us = (uint32_t) (t3 - t2);
		avg = avg - avg / 64 + vr_live.emu_us;
		vr_live.emu_us_avg = avg / 64;
		vr_live.frames++;
		vr_live.m68k_pc = SekPc;
		vr_live.msh2_pc = msh2.pc;
		vr_live.ssh2_pc = ssh2.pc;
		vr_live.sh2_off = vrde_sh2_off;
		frames_this_second++;
		if (t3 - second_start >= 1000000) {
			vr_live.fps_x10 = (uint32_t) (frames_this_second * 10000000ull / (t3 - second_start));
			printf("vr: %u.%u cuadros/s, 68k+sh2 %u us, audio %u us, vídeo %u us\n",
				(unsigned) vr_live.fps_x10 / 10, (unsigned) vr_live.fps_x10 % 10, (unsigned) vr_live.emu_us_avg,
				(unsigned) vr_live.audio_us, (unsigned) vr_live.video_us);
			frames_this_second = 0;
			second_start = t3;
		}
	}
	return 0;
}
