// SPDX-License-Identifier: GPL-2.0
/*
 * T47 bring-up experiment: keep the bootloader-provided DTB for early arm64
 * parsing and memblock reservations, then unflatten an embedded mainline board
 * description. This avoids asking the vendor LK to parse a foreign DTB.
 */
#include <linux/crc32.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/libfdt.h>
#include <linux/of_fdt.h>
#include <asm/memory.h>
#include "bringup_fdt_blob.h"

/* Made non-static by install-t47-fdt-override.py so the raw FDT export stays valid. */
extern u32 of_fdt_crc32;

void __init bringup_override_fdt(void)
{
	const void *incoming = initial_boot_params;
	phys_addr_t incoming_pa = initial_boot_params_pa;
	phys_addr_t embedded_pa = __pa_symbol(bringup_board_dtb);
	u32 incoming_size;
	u32 embedded_size;

	if (fdt_check_header(bringup_board_dtb)) {
		pr_err("T47FDT: embedded board FDT failed validation; keeping bootloader FDT\n");
		return;
	}
	if (!incoming || fdt_check_header(incoming)) {
		pr_err("T47FDT: bootloader FDT unavailable; keeping embedded board FDT inactive\n");
		return;
	}
	incoming_size = fdt_totalsize(incoming);
	embedded_size = fdt_totalsize(bringup_board_dtb);
	pr_info("T47FDT: keep %u-byte bootloader FDT at %pa for early scan and reservations; unflatten embedded %u-byte mainline FDT at %pa\n",
		incoming_size, &incoming_pa, embedded_size, &embedded_pa);
	initial_boot_params = (void *)bringup_board_dtb;
	initial_boot_params_pa = embedded_pa;
	of_fdt_crc32 = crc32_be(~0, bringup_board_dtb, embedded_size);
}
