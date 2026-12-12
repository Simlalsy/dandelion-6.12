// SPDX-License-Identifier: GPL-2.0
/*
 * splashlog.c - draw the kernel log straight onto the bootloader's splash
 *               framebuffer so a failing boot can be *seen*.
 *
 * On this board there is no accessible serial port, /dev/mem is blocked by
 * STRICT_DEVMEM, and ramoops lives at an address mainline cannot read back.
 * What the bootloader does leave behind is a live scanout buffer: LK fills it
 * with the boot logo and keeps the display controller scanning it out.  The
 * region and its geometry are described in the DT that LK hands over:
 *
 *     chosen/atag,videolfb = < fb_base, 0, islcmfound, fps, vram_size, lcmname... >
 *
 * where every cell is written little-endian.  On this unit that decodes to
 *
 *     fb_base = 0x7ec50000, vram_size = 0xfb0000,
 *     lcm     = "nt36525b_vdo_hdp_boe_xinli" (720x1600)
 *
 * Writing into it paints over the logo, so whatever the kernel printed before
 * it wedged stays on screen until the watchdog resets the board.
 *
 * Parameters (all overridable on the cmdline):
 *   splash.pa=<hex>     physical framebuffer address
 *   splash.w=<n>        width  in pixels   (default 720)
 *   splash.h=<n>        height in pixels   (default 1600)
 *   splash.bpp=<3|4>    bytes per pixel    (default 4)
 *   splash.stride=<n>   line stride in bytes (default w*bpp)
 */
#include <linux/console.h>
#include <linux/font.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/string.h>

#define SPLASH_FG	0x00ffffffu
#define SPLASH_BG	0x00000000u

static phys_addr_t sp_pa = 0x7ec50000;
static unsigned int sp_w = 720, sp_h = 1600, sp_bpp = 4, sp_stride;
static void __iomem *sp_fb;
static const struct font_desc *sp_font;
static unsigned int sp_cw = 8, sp_ch = 16, sp_cols, sp_rows;
static unsigned int sp_x, sp_y;
static bool sp_ready;
static DEFINE_SPINLOCK(sp_lock);

static inline void sp_px(unsigned int x, unsigned int y, u32 color)
{
	u8 __iomem *p;

	if (x >= sp_w || y >= sp_h)
		return;
	p = sp_fb + (size_t)y * sp_stride + (size_t)x * sp_bpp;
	if (sp_bpp == 4) {
		writel(color, p);
	} else {
		writeb(color & 0xff, p);
		writeb((color >> 8) & 0xff, p + 1);
		writeb((color >> 16) & 0xff, p + 2);
	}
}

static void sp_clear(void)
{
	unsigned int x, y;

	for (y = 0; y < sp_h; y++)
		for (x = 0; x < sp_w; x++)
			sp_px(x, y, SPLASH_BG);
}

static void sp_glyph(unsigned int col, unsigned int row, u8 ch)
{
	const u8 *g;
	unsigned int i, j;

	if (ch < 32 || ch > 126)
		ch = '?';
	g = (const u8 *)sp_font->data + (size_t)ch * sp_ch;
	for (j = 0; j < sp_ch; j++) {
		u8 bits = g[j];

		for (i = 0; i < sp_cw; i++) {
			u32 c = (bits & (0x80 >> i)) ? SPLASH_FG : SPLASH_BG;

			sp_px(col * sp_cw + i, row * sp_ch + j, c);
		}
	}
}

static void sp_putc(char c)
{
	if (c == '\n' || sp_x >= sp_cols) {
		sp_x = 0;
		sp_y++;
		if (c == '\n')
			return;
	}
	if (c == '\r')
		return;
	if (sp_y >= sp_rows) {
		/* crude scroll: clear the screen and restart at the top */
		sp_clear();
		sp_y = 0;
	}
	if (c == '\t')
		c = ' ';
	sp_glyph(sp_x, sp_y, (u8)c);
	sp_x++;
}

static void sp_write(struct console *con, const char *s, unsigned int n)
{
	unsigned long flags;
	unsigned int i;

	if (!sp_ready)
		return;
	spin_lock_irqsave(&sp_lock, flags);
	for (i = 0; i < n; i++) {
		if (s[i] == '\n')
			sp_putc('\n');
		else
			sp_putc(s[i]);
	}
	spin_unlock_irqrestore(&sp_lock, flags);
}

static struct console sp_console = {
	.name	= "splash",
	.write	= sp_write,
	.flags	= CON_PRINTBUFFER | CON_ENABLED,
	.index	= -1,
};

static int __init sp_init(void)
{
	struct device_node *np;
	const void *prop;
	int len = 0;
	u32 vram = 0;

	np = of_find_node_by_path("/chosen");
	if (np) {
		prop = of_get_property(np, "atag,videolfb", &len);
		if (prop && len >= 20) {
			const u32 *c = prop;

			sp_pa = le32_to_cpup(c);
			vram = le32_to_cpup(c + 4);
		}
		of_node_put(np);
	}

	if (!sp_stride)
		sp_stride = sp_w * sp_bpp;

	sp_font = find_font("VGA8x16");
	if (!sp_font) {
		pr_err("splash: VGA8x16 font missing\n");
		return 0;
	}
	sp_cw = sp_font->width;
	sp_ch = sp_font->height;
	sp_cols = sp_w / sp_cw;
	sp_rows = sp_h / sp_ch;

	sp_fb = ioremap(sp_pa, (size_t)sp_stride * sp_h);
	if (!sp_fb) {
		pr_err("splash: ioremap(0x%pa) failed\n", &sp_pa);
		return 0;
	}
	sp_ready = true;
	sp_clear();
	register_console(&sp_console);
	pr_info("splash: fb 0x%pa %ux%u bpp%u stride %u vram 0x%x (%ux%u chars)\n",
		&sp_pa, sp_w, sp_h, sp_bpp, sp_stride, vram, sp_cols, sp_rows);
	return 0;
}
console_initcall(sp_init);

module_param_named(pa, sp_pa, ullong, 0400);
module_param_named(w, sp_w, uint, 0400);
module_param_named(h, sp_h, uint, 0400);
module_param_named(bpp, sp_bpp, uint, 0400);
module_param_named(stride, sp_stride, uint, 0400);
