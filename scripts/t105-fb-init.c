// SPDX-License-Identifier: GPL-2.0-only
/* T105: paint one proven-single framebuffer, then exec the original T76 diagnostic init. */
#include <linux/fb.h>

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef long s64;

#define WIDTH 720U
#define HEIGHT 1600U
#define STRIDE 2944U
#define FRAME (STRIDE * HEIGHT)
#define LKFB_BASE 0x7ec50000UL
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CLOEXEC 02000000
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_SHARED 1
#define MNT_DETACH 2

static s64 sys6(s64 nr, s64 a, s64 b, s64 c, s64 d, s64 e, s64 f)
{
	register s64 x0 __asm__("x0") = a;
	register s64 x1 __asm__("x1") = b;
	register s64 x2 __asm__("x2") = c;
	register s64 x3 __asm__("x3") = d;
	register s64 x4 __asm__("x4") = e;
	register s64 x5 __asm__("x5") = f;
	register s64 x8 __asm__("x8") = nr;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory");
	return x0;
}

static int kfd = -1;
static char msg[384];
static unsigned int mlen;

static void putc(char c) { if (mlen < sizeof(msg) - 2) msg[mlen++] = c; }
static void puts(const char *s) { while (*s) putc(*s++); }
static void putu(u64 v)
{
	char t[24];
	unsigned int n = 0;
	do { t[n++] = '0' + v % 10; v /= 10; } while (v);
	while (n) putc(t[--n]);
}
static s64 putd(s64 v)
{
	if (v < 0) { putc('-'); putu((u64)(-v)); } else putu((u64)v);
	return v;
}
static void puthex(u64 v)
{
	static const char hex[] = "0123456789abcdef";
	unsigned int shift = 60;
	puts("0x");
	for (;;) { putc(hex[(v >> shift) & 15]); if (!shift) break; shift -= 4; }
}
static void send(void)
{
	msg[mlen++] = '\n';
	if (kfd >= 0) sys6(64, kfd, (s64)msg, mlen, 0, 0, 0);
	mlen = 0;
}
static void skip(const char *stage, s64 ret)
{
	mlen = 0; puts("<5>T105FB: SKIP stage="); puts(stage); puts(" ret="); putd(ret); send();
}

static int colors_ok(const struct fb_var_screeninfo *v)
{
	return v->xres == WIDTH && v->yres == HEIGHT && v->xres_virtual == WIDTH &&
	       v->yres_virtual == HEIGHT && !v->xoffset && !v->yoffset && v->bits_per_pixel == 32 &&
	       v->red.offset == 16 && v->green.offset == 8 && v->blue.offset == 0 &&
	       v->transp.offset == 24 && v->red.length == 8 && v->green.length == 8 &&
	       v->blue.length == 8 && v->transp.length == 8;
}

static int fixed_ok(const struct fb_fix_screeninfo *f)
{
	return f->smem_start == LKFB_BASE && f->smem_len == FRAME && !f->mmio_len &&
	       f->line_length == STRIDE && f->type == FB_TYPE_PACKED_PIXELS &&
	       f->visual == FB_VISUAL_TRUECOLOR;
}

static u64 digest(volatile const u8 *addr, unsigned int *bad)
{
	static const u32 bars[8] = {
		0xffff0000U, 0xff00ff00U, 0xff0000ffU, 0xffffff00U,
		0xff00ffffU, 0xffff00ffU, 0xffffffffU, 0xffff7f00U
	};
	u64 h = 14695981039346656037ULL;
	unsigned int mismatches = 0;

	for (unsigned int y = 0; y < HEIGHT; y++) {
		volatile const u32 *row = (volatile const u32 *)(addr + (u64)y * STRIDE);
		for (unsigned int x = 0; x < WIDTH; x++) {
			u32 value = row[x];
			if (value != bars[x / (WIDTH / 8)])
				mismatches++;
			for (unsigned int b = 0; b < 4; b++) {
				h ^= (value >> (b * 8)) & 0xff;
				h *= 1099511628211ULL;
			}
		}
	}
	*bad = mismatches;
	return h;
}

__attribute__((noreturn, used)) void _start(void)
{
	static const char oldinit[] = "/init.t104b";
	char *const argv[] = { (char *)oldinit, 0 };
	char *const envp[] = { 0 };
	struct fb_fix_screeninfo fix;
	struct fb_var_screeninfo var;
	volatile u8 *mapping;
	u64 fnv;
	unsigned int mismatches;
	s64 ret;

	ret = sys6(40, (s64)"devtmpfs", (s64)"/dev", (s64)"devtmpfs", 0, 0, 0);
	if (ret < 0) {
		/* Without a mounted /dev there is no usable kmsg or fb0 to touch. */
		ret = sys6(221, (s64)oldinit, (s64)argv, (s64)envp, 0, 0, 0);
		for (;;) __asm__ volatile("wfi");
	}
	kfd = (int)sys6(56, -100, (s64)"/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0, 0);
	ret = sys6(56, -100, (s64)"/dev/fb0", O_RDWR | O_CLOEXEC, 0, 0, 0);
	if (ret < 0) { skip("open_fb0", ret); goto handoff; }
	int fb = (int)ret;

	ret = sys6(29, fb, (s64)FBIOGET_FSCREENINFO, (s64)&fix, 0, 0, 0);
	if (ret < 0) { skip("fix_ioctl", ret); goto close_fb; }
	ret = sys6(29, fb, (s64)FBIOGET_VSCREENINFO, (s64)&var, 0, 0, 0);
	if (ret < 0) { skip("var_ioctl", ret); goto close_fb; }
	if (!fixed_ok(&fix)) { skip("fix_geometry", 0); goto close_fb; }
	if (!colors_ok(&var)) { skip("var_geometry", 0); goto close_fb; }

	ret = sys6(222, 0, FRAME, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
	if ((u64)ret >= (u64)-4095) { skip("mmap", ret); goto close_fb; }
	mapping = (volatile u8 *)ret;
	static const u32 bars[8] = {
		0xffff0000U, 0xff00ff00U, 0xff0000ffU, 0xffffff00U,
		0xff00ffffU, 0xffff00ffU, 0xffffffffU, 0xffff7f00U
	};
	/* Only the 720 visible words per 2944-byte row; the 64 padding bytes are never touched. */
	for (unsigned int y = 0; y < HEIGHT; y++) {
		volatile u32 *row = (volatile u32 *)(mapping + (u64)y * STRIDE);
		for (unsigned int x = 0; x < WIDTH; x++)
			row[x] = bars[x / (WIDTH / 8)];
	}
	__asm__ volatile("dmb ish" ::: "memory");
	fnv = digest(mapping, &mismatches);
	if (mismatches) {
		mlen = 0; puts("<5>T105FB: READBACK_FAIL mismatches="); putu(mismatches);
		puts(" fnv64="); puthex(fnv); send();
	} else {
		mlen = 0; puts("<5>T105FB: PAINT_OK geom=720x1600 stride=2944 bpp=32 frame=4710400 base=");
		puts("0x7ec50000 fnv64="); puthex(fnv); puts(" mismatches=0"); send();
	}
	ret = sys6(215, (s64)mapping, FRAME, 0, 0, 0, 0);
	if (ret < 0) skip("munmap", ret);
close_fb:
	ret = sys6(57, fb, 0, 0, 0, 0, 0);
	if (ret < 0) skip("close_fb0", ret);
handoff:
	/* Restore the empty initramfs /dev so the original init starts from its proven state. */
	sys6(39, (s64)"/dev", MNT_DETACH, 0, 0, 0, 0);
	if (kfd >= 0) sys6(57, kfd, 0, 0, 0, 0, 0);
	ret = sys6(221, (s64)oldinit, (s64)argv, (s64)envp, 0, 0, 0);
	for (;;) __asm__ volatile("wfi");
}
