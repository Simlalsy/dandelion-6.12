// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <endian.h>
#include <libfdt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32, __be32;
typedef uint64_t u64;
typedef uintptr_t phys_addr_t;
#define IS_ENABLED(x) (x)
#define IS_ALIGNED(x, n) ((x) % (n) == 0)
#define SZ_4K 4096
#define cpu_to_be32 htobe32
#define __init
#define __initconst
#define __pa_symbol(p) ((uintptr_t)(p))
#define pr_info(fmt, a, b) ((void)(a), (void)(b))
#define pr_err(...) ((void)0)
#define crc32_be(...) 1U
#define early_initcall(fn) static int (*publish)(void) = fn
static int (*publish)(void);
static u8 bringup_board_dtb[2048] __attribute__((aligned(8)));
static void *initial_boot_params;
static phys_addr_t initial_boot_params_pa;
u32 of_fdt_crc32;
struct property { char *name; int length; void *value; };
static struct property *added;
struct device_node { const char *full_name; };
static struct device_node chosen_node, *of_chosen;
#define kbasename(s) (strrchr((s), '/') ? strrchr((s), '/') + 1 : (s))
static bool compatible;
#define of_machine_is_compatible(s) (compatible && !strcmp((s), "xiaomi,dandelion"))
#define of_add_property(node, p) (assert((node) == &chosen_node && !added), added = (p), 0)

static inline u32 get_unaligned_le32(const void *p)
{
	u32 x;
	memcpy(&x, p, sizeof(x));
	return le32toh(x);
}

static inline u64 get_unaligned_le64(const void *p)
{
	u64 x;
	memcpy(&x, p, sizeof(x));
	return le64toh(x);
}

#include "override.inc"

int main(int argc, char **argv)
{
	u8 lk[2048] __attribute__((aligned(8))), tag[64];
	int len = fread(tag, 1, sizeof(tag), stdin);
	assert(argc == 2 && len < (int)sizeof(tag));
	const char *test = argv[1];
	assert(!fdt_create_empty_tree(lk, sizeof(lk)));
	assert(!fdt_create_empty_tree(bringup_board_dtb, sizeof(bringup_board_dtb)));
	int node = fdt_add_subnode(lk, 0, !strcmp(test, "unit") ? "chosen@0" : "chosen");
	assert(node >= 0);
	assert(!fdt_setprop_string(lk, node, "lcmname", "nt36525b_vdo_hdp_boe_xinli_drv"));
	if (strcmp(test, "standalone"))
		assert(!fdt_setprop(lk, node, "atag,videolfb", tag, len));
	if (!strcmp(test, "bad_board"))
		bringup_board_dtb[0] = 0;
	if (!strcmp(test, "bad_lk"))
		lk[0] = 0;
	initial_boot_params = lk;
	bringup_override_fdt();
	bool fallback = !strcmp(test, "bad_board") || !strcmp(test, "bad_lk");
	assert(initial_boot_params == (fallback ? lk : bringup_board_dtb));
	assert(of_fdt_crc32 == !fallback);
	assert(!added);
	memset(lk, 0, sizeof(lk));
	chosen_node.full_name = !strcmp(test, "live_unit") ? "chosen@0" : "chosen";
	of_chosen = !strcmp(test, "no_live_chosen") ? NULL : &chosen_node;
	compatible = strcmp(test, "other_board");
	if (publish)
		assert(!publish());
	if (!added) {
		puts("0");
		return 0;
	}
	assert(!strcmp(added->name, "xiaomi,xinli-fps-x100") && added->length == 4);
	printf("%u\n", be32toh(*(const __be32 *)added->value));
	return 0;
}
