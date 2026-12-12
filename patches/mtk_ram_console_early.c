// SPDX-License-Identifier: GPL-2.0
/*
 * mtk_ram_console_early.c - mirror printk into the MediaTek DRAM console area
 *
 * The MediaTek bootloader keeps a "kedump" list of physical regions that it
 * copies into the expdb partition on every boot.  One of those entries is the
 * DRAM console:
 *
 *     kedump add: SYS_PSTORE_RAW[1] e0000/e0000@1a00
 *
 * which is exactly the region the vendor kernel calls
 *
 *     RAM_CONSOLE pstore_addr:0x47C90000, pstore_size:0xE0000
 *
 * Mainline has no idea about it, so a kernel that dies during early init leaves
 * nothing behind on this board (no serial port, /dev/mem blocked, ramoops at a
 * different address and not even registered yet).  This driver registers a
 * console very early (console_initcall, i.e. before any *_initcall runs) whose
 * write() drops every character straight into that region through an uncached
 * mapping.  Whatever the kernel printed before it wedged stays in DRAM and is
 * copied into expdb by the next boot, which is readable from recovery.
 *
 * Layout inside the region:
 *   0x0000  magic "MTKRC001" + u32 write position + u32 total
 *   0x0100  ring buffer of raw characters
 *
 * The region must be reserved in the device tree (no-map) so the allocator
 * never hands it out.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/console.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/init.h>
#include <linux/string.h>

#define MTKRC_MAGIC		"MTKRC001"
#define MTKRC_DEFAULT_ADDR	0x47c90000
#define MTKRC_DEFAULT_SIZE	0xe0000
#define MTKRC_DATA_OFF		0x100

static void __iomem *mtkrc_base;
static u32 mtkrc_size;
static u32 mtkrc_pos;
static DEFINE_SPINLOCK(mtkrc_lock);

static void mtkrc_poke(u32 off, const void *src, u32 len)
{
	const u8 *p = src;
	u32 i;

	for (i = 0; i < len; i++)
		writeb(p[i], mtkrc_base + off + i);
}

static void mtkrc_write(struct console *con, const char *s, unsigned int n)
{
	unsigned long flags;
	u32 data_size, i;

	if (!mtkrc_base || !n)
		return;

	data_size = mtkrc_size - MTKRC_DATA_OFF;

	spin_lock_irqsave(&mtkrc_lock, flags);
	for (i = 0; i < n; i++) {
		writeb(s[i], mtkrc_base + MTKRC_DATA_OFF +
				(mtkrc_pos % data_size));
		mtkrc_pos++;
	}
	/* publish the write position last so a reader can always recover */
	writel(mtkrc_pos, mtkrc_base + 0x0c);
	spin_unlock_irqrestore(&mtkrc_lock, flags);
}

static struct console mtkrc_console = {
	.name	= "mtkrc",
	.write	= mtkrc_write,
	.flags	= CON_PRINTBUFFER | CON_ENABLED,
	.index	= -1,
};

static int __init mtkrc_init(void)
{
	struct device_node *np;
	phys_addr_t addr = MTKRC_DEFAULT_ADDR;
	u32 size = MTKRC_DEFAULT_SIZE;

	np = of_find_node_by_name(NULL, "mtk-ram-console");
	if (np) {
		struct resource r;

		if (of_address_to_resource(np, 0, &r) == 0) {
			addr = r.start;
			size = resource_size(&r);
		}
		of_node_put(np);
	}

	if (size < MTKRC_DATA_OFF + 0x1000)
		size = MTKRC_DEFAULT_SIZE;

	mtkrc_base = ioremap(addr, size);
	if (!mtkrc_base) {
		pr_err("mtkrc: ioremap(0x%pa) failed\n", &addr);
		return 0;
	}
	mtkrc_size = size;

	/* header: magic, pad, write position at +0x0c */
	mtkrc_poke(0, MTKRC_MAGIC, 8);
	writel(0, mtkrc_base + 0x08);
	writel(0, mtkrc_base + 0x0c);

	register_console(&mtkrc_console);

	pr_info("mtkrc: ram console at 0x%pa size 0x%x, registered\n",
		&addr, size);
	return 0;
}
console_initcall(mtkrc_init);
