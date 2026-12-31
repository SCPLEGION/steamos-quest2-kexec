// q2splash: the boot animation, drawn on /dev/fb0 from the first moment of Stage 1 until the desktop is shown.
// It is started by Stage 1's init and lives on through switch_root, so it keeps handles to /dev, /proc and /run instead of using paths.
// The bar shows real stages only: 0 Stage 1, 1 the SteamOS disk is attached, 2 systemd runs, 3 the display server runs.
// If the boot takes too long it gives the text console back, so that errors can be read.   Test: q2splash --frames DIR
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "art.h"

enum { PW = 1920, PH = 3664, EW = PH / 2, EH = PW };    // panel as scanned out; one eye, upright
enum { GREEN = 0x4ADE80, WHITE = 0xE4E4E7, DIM = 0x8A8A94, TRACK = 0x1A3D28, BG = 0x09090B, GRID = 0x12241A };
enum { NOSE = 50, BARW = 620, LETTERW = 90, GIVEUP = 240 };
static uint32_t *back;                                  // both eyes in panel layout
static volatile sig_atomic_t stop;
static void on_stop(int s) { (void)s; stop = 1; }

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static double ease(double u) { u = u < 0 ? 0 : u > 1 ? 1 : u; return 1 - (1 - u) * (1 - u) * (1 - u); }

// The panel is mounted turned: up is towards column 0.  The left eye looks at the lower half, the right eye at the upper one.
static inline uint32_t *px(int eye, int x, int y) { return back + (size_t)((eye ? 0 : EW) + EW - 1 - x) * PW + y; }
static inline void blend(uint32_t *d, uint32_t c, int a)
{
	uint32_t o = *d, r = 0;
	for (int s = 0; s < 24; s += 8) { int b = o >> s & 255, f = c >> s & 255; r |= (uint32_t)(b + (f - b) * a / 255) << s; }
	*d = r | 0xff000000u;
}
static void rect(int eye, int x, int y, int w, int h, uint32_t c, int a)
{
	for (int i = x < 0 ? 0 : x; i < x + w && i < EW; i++) for (int j = y < 0 ? 0 : y; j < y + h && j < EH; j++) blend(px(eye, i, j), c, a);
}
// a sprite centred on cx, squeezed horizontally by "turn" (a letter turning around its upright axis)
static void sprite(int eye, const struct sprite *s, double cx, int y, double turn, uint32_t c, int a)
{
	double w = s->w * turn; if (w < 1) return;
	for (int i = (int)(cx - w / 2); i <= (int)(cx + w / 2); i++) {
		double u = (i + 0.5 - (cx - w / 2)) / turn - 0.5; if (i < 0 || i >= EW || u < 0 || u > s->w - 1) continue;
		int k = (int)u, f = (int)((u - k) * 256), n = k + 1 < s->w ? k + 1 : k;
		for (int j = 0; j < s->h && y + j < EH; j++) {
			int v = (s->a[j * s->w + k] * (256 - f) + s->a[j * s->w + n] * f) >> 8;
			if (v) blend(px(eye, i, y + j), c, v * a / 255);
		}
	}
}
static void frame(double t, int stage, double shown)
{
	const int cy = EH / 2, top = cy - 190, bar = cy + 40, hx0 = 380, hx1 = EW - 380, hy0 = cy - 420, hy1 = cy + 420;
	for (int eye = 0; eye < 2; eye++) {
		int c = EW / 2 + (eye ? -NOSE : NOSE);
		rect(eye, hx0, hy0, hx1 - hx0, hy1 - hy0, BG, 255);
		// the grid lies further away than the logo: it is moved less towards the nose
		int gx = EW / 2 + (eye ? -(NOSE - 14) : NOSE - 14), scan = hy0 + (int)(fmod(t * 0.16, 1.0) * (hy1 - hy0));
		for (int k = -6; k <= 6; k++) { int x = gx + k * 84; if (x > hx0 && x < hx1) rect(eye, x, hy0, 2, hy1 - hy0, GRID, 255); }
		for (int y = cy - 420; y < hy1; y += 84) { int d = abs(y - scan); rect(eye, hx0, y, hx1 - hx0, 2, d < 120 ? 0x1F5A38 : GRID, d < 120 ? 255 - d : 255); }
		double slot[7]; for (int i = 0; i < 7; i++) slot[i] = (i - 3.0 + (i > 4 ? 0.22 : -0.22)) * LETTERW;
		for (int i = 0; i < 7; i++) {
			double x = slot[i], turn = 1;
			if (i == 0 || i == 4) x = slot[2] + (i ? 45 : -45) + (slot[i] - slot[2] - (i ? 45 : -45)) * ease((t - 0.2) / 0.8);
			else { double t0 = i < 4 ? 0.7 + 0.2 * (i - 1) : 1.5 + 0.2 * (i - 5); if (t < t0) continue; turn = sin(M_PI / 2 * ease((t - t0) / 0.7)); }
			sprite(eye, &LETTER[i], c + x, top, turn, i < 5 ? GREEN : WHITE, 255);
		}
		int x0 = c - BARW / 2, w = (int)(BARW * shown + 0.5);
		rect(eye, x0, bar, BARW, 6, TRACK, 255); rect(eye, x0, bar, w, 6, GREEN, 255);
		int r = x0 + (int)((0.5 - 0.5 * cos(t * 1.8)) * (BARW - 90)); rect(eye, r, bar, 90, 6, WHITE, 90);      // alive, not a progress claim
		const struct sprite *s = &STATUS[stage]; sprite(eye, s, x0 + s->w / 2.0, bar + 26, 1, DIM, 255);
		if ((int)(t * 2) % 2 == 0) rect(eye, x0 + s->w + 10, bar + 32, 18, 34, GREEN, 255);
	}
}

static int devfd, procfd, runfd, ttyfd = -1, fbfd = -1;
static uint8_t *front; static size_t frontlen; static uint32_t stride; static char fbid[17];
static int has(int dir, const char *p, const char *want)
{
	char b[64]; int f = openat(dir, p, O_RDONLY | O_CLOEXEC); if (f < 0) return 0;
	ssize_t n = read(f, b, 63); close(f); if (n < 0) n = 0; b[n] = 0;
	return !want || !strncmp(b, want, strlen(want));
}
// fb0 changes hands once: first the bootloader's framebuffer, then the display driver's.  Returns 1 when a new one was mapped.
static int attach(void)
{
	struct fb_fix_screeninfo f; struct fb_var_screeninfo v; int fd = openat(devfd, "fb0", O_RDWR | O_CLOEXEC); if (fd < 0) return 0;
	if (ioctl(fd, FBIOGET_FSCREENINFO, &f) || ioctl(fd, FBIOGET_VSCREENINFO, &v) || !strncmp(f.id, fbid, 16) ||
	    v.xres != PW || v.yres != PH || v.bits_per_pixel != 32) { close(fd); return 0; }
	size_t len = (size_t)f.line_length * PH; void *m = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (m == MAP_FAILED) { close(fd); return 0; }
	if (front) munmap(front, frontlen);
	if (fbfd >= 0) close(fbfd);
	fbfd = fd; front = m; frontlen = len; stride = f.line_length; memcpy(fbid, f.id, 16); return 1;
}
static void quiet_console(int *changed)
{
	int m = -1; if (ttyfd < 0) ttyfd = openat(devfd, "tty0", O_RDWR | O_CLOEXEC | O_NOCTTY);
	if (ttyfd >= 0 && !ioctl(ttyfd, KDGETMODE, &m) && m != KD_GRAPHICS) { ioctl(ttyfd, KDSETMODE, KD_GRAPHICS); *changed = 1; }
}
static void clear(void) { for (size_t i = 0; i < (size_t)PW * PH; i++) back[i] = 0xff000000u | BG; }

int main(int argc, char **argv)
{
	back = malloc((size_t)PW * PH * 4); if (!back) return 1;
	if (argc == 3 && !strcmp(argv[1], "--frames")) {
		static const double T[] = { 0.1, 0.8, 1.2, 2.0, 5.0, 9.3 };
		for (int k = 0; k < 6; k++) {
			char n[256]; snprintf(n, sizeof n, "%s/f%d.raw", argv[2], k); clear(); double a = now(); frame(T[k], k < 3 ? 0 : k - 2, k < 3 ? 0.05 : (k - 2) / 3.0);
			fprintf(stderr, "frame %d: %.1f ms\n", k, (now() - a) * 1e3); FILE *f = fopen(n, "wb"); if (!f) return 1; fwrite(back, 4, (size_t)PW * PH, f); fclose(f);
		}
		return 0;
	}
	devfd = open("/dev", O_PATH | O_DIRECTORY); procfd = open("/proc", O_PATH | O_DIRECTORY); runfd = open("/run", O_PATH | O_DIRECTORY);
	if (devfd < 0 || procfd < 0 || runfd < 0) return 1;
	signal(SIGTERM, on_stop); signal(SIGINT, on_stop); signal(SIGHUP, SIG_IGN);
	double t0 = now(), shown = 0.02, checked = -1; int stage = 0, full = 0; clear();
	while (!stop) {
		double t = now() - t0;
		if (t - checked > 0.25) {
			checked = t; if (attach()) full = 1;
			if (stage < 1 && has(runfd, "rootok", 0)) stage = 1;
			if (stage < 2 && has(procfd, "1/comm", "systemd")) stage = 2;
			if (has(runfd, "q2kms.master", 0)) stage = 3;
			// q2kmsd shows the desktop now, or the desktop draws on fb0 itself because q2kmsd could not
			if (has(runfd, "q2kms.ready", 0) || has(runfd, "q2kms.failed", 0) || has(runfd, "q2kms.giveup", 0)) break;
			if (t > GIVEUP) { if (ttyfd >= 0) ioctl(ttyfd, KDSETMODE, KD_TEXT); return 2; }
		}
		quiet_console(&full);
		shown += ((stage + 0.05) / 3.0 - shown) * 0.08;
		if (front) {
			frame(t, stage, shown);
			for (int y = 0; y < PH; y++) {
				int e = y % EW, x0 = full ? 0 : EH / 2 - 420, n = full ? PW : 840;
				if (full || (e >= 380 && e < EW - 380)) memcpy(front + (size_t)y * stride + x0 * 4, back + (size_t)y * PW + x0, n * 4);
			}
			full = 0;
		}
		struct timespec s = { 0, 25 * 1000 * 1000 }; nanosleep(&s, 0);
	}
	return 0;
}
