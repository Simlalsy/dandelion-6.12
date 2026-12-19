// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <asm/early_ioremap.h>

#define PMSG_PHYS		0x47d60000UL
#define PMSG_DATA		12
#define SETUP_OFF		0x100
#define TAIL_OFF		0x200
#define TRACE_OFF		0x800
#define TRACE_MAGIC		0x54303454	/* "T40T" */
#define TRACE_LIMIT		7600
#define WATERMARK_OFF		0x8000
#define PMSG_SIZE		0x10000
#define SLOT			8

static void __iomem *base __initdata;
static void __iomem *trace_base;
static unsigned int trace_count;

void __init bringup_setup_mark(int stage);

static void __init put_tag(unsigned int off, const char tag[SLOT])
{
	int i;
	u64 value = 0;

	for (i = 0; i < SLOT && tag[i]; i++)
		value |= (u64)(u8)tag[i] << (8 * i);
	/* The 12-byte ramoops header leaves the first slot only word aligned. */
	writel_relaxed(lower_32_bits(value), base + off);
	writel_relaxed(upper_32_bits(value), base + off + 4);
	dsb(sy);
}

void __init bringup_setup_mark(int stage)
{
	static const char tags[][SLOT] __initconst = {
		"S1IORM", "S2FDT", "S3PARM", "S4SCS",
		"S5IDMAP", "S6EFI", "S7MEMB", "S8PAGE",
	};
	unsigned int off;

	if (stage == 1) {
		base = early_ioremap(PMSG_PHYS, PAGE_SIZE);
		if (!base)
			return;
		writel(0, base + 8);
		writel(0, base + 4);
		writel(0x43474244, base);
		for (off = PMSG_DATA; off < TAIL_OFF; off += 4)
			writel_relaxed(0, base + off);
		put_tag(PMSG_DATA, "T39ALGN");
		writel(TAIL_OFF - PMSG_DATA, base + 8);
	}
	if (!base || stage < 1 || stage > ARRAY_SIZE(tags))
		return;
	put_tag(SETUP_OFF + (stage - 1) * SLOT, tags[stage - 1]);
	if (stage == ARRAY_SIZE(tags)) {
		early_iounmap(base, PAGE_SIZE);
		base = NULL;
	}
}

/*
 * Persistent initcall trace for T40. The pmsg region is excluded from the
 * linear map by LK, so this needs its own ioremap. Entries are published in
 * order: a non-zero tag in a slot is only trusted up to the trailing count.
 * do_one_initcall passes function addresses; init/main.c passes milestone
 * tags with the top nibble 0xE, which cannot collide with kernel text.
 */
void bringup_trace(unsigned long tag)
{
	unsigned int idx;

	if (!trace_base) {
		if (pfn_is_map_memory(PHYS_PFN(PMSG_PHYS)))
			return;
		trace_base = ioremap(PMSG_PHYS, PMSG_SIZE);
		if (!trace_base)
			return;
		writel(TRACE_MAGIC, trace_base + TRACE_OFF);
		writel(0, trace_base + TRACE_OFF + 4);
		dsb(sy);
	}
	idx = trace_count;
	if (idx >= TRACE_LIMIT)
		return;
	writel(lower_32_bits((u64)tag), trace_base + TRACE_OFF + 8 + idx * 4);
	dsb(sy);
	trace_count = idx + 1;
	writel(trace_count, trace_base + TRACE_OFF + 4);
	dsb(sy);
}

static int __init ladder_early(void)
{
	unsigned int off;

	/* LK excludes this page range from the linear map on dandelion. */
	if (pfn_is_map_memory(PHYS_PFN(PMSG_PHYS)))
		return 0;
	base = ioremap(PMSG_PHYS, PMSG_SIZE);
	if (!base)
		return 0;
	if (readl(base + PMSG_DATA) != 0x41393354 ||
	    readl(base + PMSG_DATA + 4) != 0x004e474c) {
		iounmap(base);
		base = NULL;
		return 0;
	}
	put_tag(PMSG_DATA + SLOT, "R1ERLY");
	for (off = WATERMARK_OFF; off < PMSG_SIZE; off += SLOT) {
		writel_relaxed(0x4d393354, base + off);
		writel_relaxed(0x214b5241, base + off + 4);
	}
	writel(PMSG_SIZE - PMSG_DATA, base + 8);
	dsb(sy);
	return 0;
}
early_initcall(ladder_early);

static int __init ladder_mark(int n, const char *tag)
{
	if (base)
		put_tag(PMSG_DATA + n * SLOT, tag);
	return 0;
}

static int __init ladder_pure(void) { return ladder_mark(2, "R2PURE"); }
pure_initcall(ladder_pure);
static int __init ladder_core(void) { return ladder_mark(3, "R3CORE"); }
core_initcall(ladder_core);
static int __init ladder_postcore(void) { return ladder_mark(4, "R4POST"); }
postcore_initcall(ladder_postcore);
static int __init ladder_arch(void) { return ladder_mark(5, "R5ARCH"); }
arch_initcall(ladder_arch);
static int __init ladder_subsys(void) { return ladder_mark(6, "R6SUBS"); }
subsys_initcall(ladder_subsys);
static int __init ladder_device(void) { return ladder_mark(7, "R7DEVC"); }
device_initcall(ladder_device);

static int __init ladder_late(void)
{
	if (base) {
		ladder_mark(8, "R8LATE");
		iounmap(base);
		base = NULL;
	}
	return 0;
}
late_initcall_sync(ladder_late);
