// SPDX-License-Identifier: GPL-2.0
/*
 * mtk_kmsg_dump.c - dump the kernel log buffer to a raw block device on panic
 *
 * Why this exists: on this board a panic can be observed neither over a serial
 * console (no physical access) nor through ramoops (the recovery kernel cannot
 * read back physical RAM: /dev/mem is rejected by STRICT_DEVMEM and /proc/kcore
 * is absent).  pstore/blk only registers at late_initcall, so an early panic is
 * lost.  This dumper is registered as early as subsys_initcall and, from the
 * panic path, writes the whole log buffer straight to eMMC with an already
 * resolvable block device, so the next boot can simply dd it out.
 *
 * Usage:
 *   cmdline   mtdump.blkdev=/dev/mmcblk0p6 [mtdump.max=4096]
 *   manual    echo 1 > /proc/mtdump
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/kmsg_dump.h>
#include <linux/fs.h>
#include <linux/file.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/pagemap.h>
#include <linux/string.h>

#define MTDUMP_MAGIC	"MTKDUMP01"
#define MTDUMP_MAGIC_LEN 8

static char mtdump_blkdev[80] = "/dev/mmcblk0p6";
static unsigned int mtdump_max_kb = 4096;
module_param_string(blkdev, mtdump_blkdev, sizeof(mtdump_blkdev), 0400);
MODULE_PARM_DESC(blkdev, "block device to store the kernel log dump");
module_param_named(max, mtdump_max_kb, uint, 0400);
MODULE_PARM_DESC(max, "max dump size in KB");

static struct kmsg_dumper mtdump_dumper;
static bool mtdump_running;

static int mtdump_do_dump(const char *reason)
{
	struct file *f;
	loff_t pos = 0;
	char *buf;
	const size_t buf_sz = PAGE_SIZE;
	char header[80];
	int hlen;
	unsigned int written = 0;
	size_t limit = (size_t)mtdump_max_kb * 1024;
	struct kmsg_dump_iter iter;
	size_t len = 0;

	if (mtdump_running)
		return -EBUSY;
	mtdump_running = true;

	f = filp_open(mtdump_blkdev, O_WRONLY | O_LARGEFILE, 0);
	if (IS_ERR(f)) {
		pr_err("mtdump: cannot open %s (%ld)\n", mtdump_blkdev, PTR_ERR(f));
		mtdump_running = false;
		return PTR_ERR(f);
	}

	buf = kmalloc(buf_sz, GFP_ATOMIC);
	if (!buf) {
		filp_close(f, NULL);
		mtdump_running = false;
		return -ENOMEM;
	}

	hlen = scnprintf(header, sizeof(header), "%s %s\n", MTDUMP_MAGIC, reason);
	kernel_write(f, header, hlen, &pos);

	kmsg_dump_rewind(&iter);
	while (kmsg_dump_get_line(&iter, true, buf, buf_sz, &len)) {
		if (!len)
			continue;
		if (kernel_write(f, buf, len, &pos) < 0)
			break;
		written += len;
		if (written > limit)
			break;
	}
	kernel_write(f, "\nEND-" MTDUMP_MAGIC "\n", 16, &pos);
	filemap_flush(f->f_mapping);

	pr_info("mtdump: wrote %u bytes to %s (reason=%s)\n",
		written, mtdump_blkdev, reason);

	kfree(buf);
	filp_close(f, NULL);
	mtdump_running = false;
	return 0;
}

static void mtdump_cb(struct kmsg_dumper *dumper, struct kmsg_dump_detail *detail)
{
	switch (detail->reason) {
	case KMSG_DUMP_OOPS:
		mtdump_do_dump("oops");
		break;
	case KMSG_DUMP_PANIC:
		mtdump_do_dump("panic");
		break;
	case KMSG_DUMP_EMERG:
		mtdump_do_dump("emerg");
		break;
	default:
		break;
	}
}

static ssize_t mtdump_proc_write(struct file *file, const char __user *ubuf,
				 size_t count, loff_t *ppos)
{
	mtdump_do_dump("manual");
	return count;
}

static const struct proc_ops mtdump_proc_ops = {
	.proc_write = mtdump_proc_write,
};

static int __init mtdump_init(void)
{
	mtdump_dumper.dump = mtdump_cb;
	kmsg_dump_register(&mtdump_dumper);
	proc_create("mtdump", 0200, NULL, &mtdump_proc_ops);
	pr_info("mtdump: registered, blkdev=%s max=%uKB\n",
		mtdump_blkdev, mtdump_max_kb);
	return 0;
}
subsys_initcall(mtdump_init);

/*
 * Reaching late_initcall means every device initcall finished.  Drop a marker
 * so a boot that dies later can still be told apart from one that never got
 * this far.
 */
static int __init mtdump_boot_marker(void)
{
	mtdump_do_dump("boot");
	return 0;
}
late_initcall(mtdump_boot_marker);
