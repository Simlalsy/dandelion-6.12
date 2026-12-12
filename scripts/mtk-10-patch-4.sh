#!/bin/bash
# Apply the 4 low-risk MT6765 driver ports into the ACK 6.12 tree:
# watchdog, mailbox(GCE), mmc, scpsys(pm-domains).
# Each edit asserts its anchor occurs exactly once, so a silent no-op fails loudly.
exec python3 - <<'PYEOF'
import sys

DST = "/root/src/ack-6.12"
REF = "/mnt/e/dandelion-6.12/refs/rabbit-r1"
ok, err = [], []

def rd(p):
    with open(p, "r", encoding="utf-8", errors="surrogateescape") as f:
        return f.read()

def wr(p, t):
    with open(p, "w", encoding="utf-8", errors="surrogateescape") as f:
        f.write(t)

def sub_once(path, old, new, label):
    t = rd(path)
    n = t.count(old)
    if n != 1:
        err.append("%s: expected 1 occurrence of anchor, found %d" % (label, n))
        return False
    wr(path, t.replace(old, new, 1))
    ok.append(label)
    return True

# ------------------------------------------------------------- 1. WATCHDOG
WDT = DST + "/drivers/watchdog/mtk_wdt.c"
sub_once(WDT,
         "#include <dt-bindings/reset/mediatek,mt6735-wdt.h>\n",
         "#include <dt-bindings/reset/mediatek,mt6735-wdt.h>\n"
         "#include <dt-bindings/reset/mediatek,mt6765-resets.h>\n",
         "wdt: include mt6765 resets header")

sub_once(WDT,
         "static const struct mtk_wdt_data mt6795_data = {",
         "static const struct mtk_wdt_data mt6765_data = {\n"
         "\t.toprgu_sw_rst_num = MT6765_TOPRGU_RST_NUM,\n"
         "};\n"
         "\n"
         "static const struct mtk_wdt_data mt6795_data = {",
         "wdt: mt6765_data instance")

sub_once(WDT,
         '\t{ .compatible = "mediatek,mt6735-wdt", .data = &mt6735_data },\n',
         '\t{ .compatible = "mediatek,mt6735-wdt", .data = &mt6735_data },\n'
         '\t{ .compatible = "mediatek,mt6765-wdt", .data = &mt6765_data },\n',
         "wdt: of_match entry")

# ------------------------------------------------------------- 2. MAILBOX GCE
GCE = DST + "/drivers/mailbox/mtk-cmdq-mailbox.c"
sub_once(GCE,
         "static const struct gce_plat gce_plat_mt6779 = {",
         "static const struct gce_plat gce_plat_mt6765 = {\n"
         "\t.thread_nr = 16,\n"
         "\t.shift = 0,\n"
         "\t.control_by_sw = false,\n"
         "\t.gce_num = 1\n"
         "};\n"
         "\n"
         "static const struct gce_plat gce_plat_mt6779 = {",
         "gce: gce_plat_mt6765 instance")

sub_once(GCE,
         '\t{.compatible = "mediatek,mt6779-gce", .data = (void *)&gce_plat_mt6779},\n',
         '\t{.compatible = "mediatek,mt6765-gce", .data = (void *)&gce_plat_mt6765},\n'
         '\t{.compatible = "mediatek,mt6779-gce", .data = (void *)&gce_plat_mt6779},\n',
         "gce: of_match entry")

# ------------------------------------------------------------- 3. MMC
MMC = DST + "/drivers/mmc/host/mtk-sd.c"
MT6765_COMPAT = """static const struct mtk_mmc_compatible mt6765_compat = {
\t.clk_div_bits = 12,
\t.recheck_sdio_irq = false,
\t.hs400_tune = false,
\t/*
\t * Its pad delays, and the data strobe's with them, live in the top
\t * block. 6.12 maps that block from the second "reg" entry and uses it
\t * whenever it is present, so no explicit needs_top_base flag is needed.
\t */
\t.pad_tune_reg = MSDC_PAD_TUNE0,
\t.async_fifo = true,
\t.data_tune = false,
\t.busy_check = true,
\t.stop_clk_fix = true,
\t.enhance_rx = true,
\t.support_64g = false,
};

"""
sub_once(MMC,
         "static const struct mtk_mmc_compatible mt6779_compat = {",
         MT6765_COMPAT + "static const struct mtk_mmc_compatible mt6779_compat = {",
         "mmc: mt6765_compat instance")

sub_once(MMC,
         '\t{ .compatible = "mediatek,mt6779-mmc", .data = &mt6779_compat},\n',
         '\t{ .compatible = "mediatek,mt6765-mmc", .data = &mt6765_compat},\n'
         '\t{ .compatible = "mediatek,mt6779-mmc", .data = &mt6779_compat},\n',
         "mmc: of_match entry")

# ------------------------------------------------------------- 4. SCPSYS
h = rd(REF + "/drivers/pmdomain/mediatek/mt6765-pm-domains.h")

# 4a. 6.12's scpsys_domain_data has no ext_sram_iso_offs / ext_sram_iso_mask.
h = h.replace(
    "\t\t/* MD_SRAM_ISO_CON and MD_EXTRA_PWR_CON */\n"
    "\t\t.ext_sram_iso_offs = 0x394,\n"
    "\t\t.ext_sram_iso_mask = BIT(0),\n"
    "\t\t.ext_buck_iso_offs = 0x398,\n",
    "\t\t/* MD_EXTRA_PWR_CON */\n"
    "\t\t.ext_buck_iso_offs = 0x398,\n")

# 4b. MODEM_LEGACY_PWRSEQ / EXT_SRAM_ISO caps are 7.3.8-only.
h = h.replace(
    "\t\t.caps = MTK_SCPD_MODEM_LEGACY_PWRSEQ | MTK_SCPD_EXT_SRAM_ISO |\n"
    "\t\t\tMTK_SCPD_KEEP_DEFAULT_OFF | MTK_SCPD_ACTIVE_WAKEUP,\n",
    "\t\t.caps = MTK_SCPD_KEEP_DEFAULT_OFF | MTK_SCPD_ACTIVE_WAKEUP,\n")

# 4c. The per-SoC bus_prot_blocks list is a 7.3.8 concept.
h = h.replace(
    "static enum scpsys_bus_prot_block scpsys_bus_prot_blocks_mt6765[] = {\n"
    "\tBUS_PROT_BLOCK_INFRA,\n"
    "};\n\n", "")

h = h.replace(
    "\t.bus_prot_blocks = scpsys_bus_prot_blocks_mt6765,\n"
    "\t.num_bus_prot_blocks = ARRAY_SIZE(scpsys_bus_prot_blocks_mt6765),\n", "")

# 4d. _BUS_PROT() gained a leading _hwip argument in 7.3.8; 6.12 carries the
#     bus-prot component in the flags word instead.
h = h.replace(
    "\t\t\t_BUS_PROT(INFRA, BIT(18), 0x2a8, 0x2ac, 0, 0x258,\n"
    "\t\t\t\t  BUS_PROT_IGNORE_CLR_ACK),\n",
    "\t\t\t_BUS_PROT(BIT(18), 0x2a8, 0x2ac, 0, 0x258,\n"
    "\t\t\t\t  BUS_PROT_COMPONENT_INFRA |\n"
    "\t\t\t\t  BUS_PROT_IGNORE_CLR_ACK),\n")

h = h.replace(
    "/*\n"
    " * MT6765 power domain support\n"
    " */\n",
    "/*\n"
    " * MT6765 power domain support, adapted to the 6.12 scpsys data model:\n"
    " *  - no .ext_sram_iso_offs/.ext_sram_iso_mask (fields absent in 6.12);\n"
    " *    MD_SRAM_ISO_CON (0x394) is therefore not driven here\n"
    " *  - no MTK_SCPD_MODEM_LEGACY_PWRSEQ / MTK_SCPD_EXT_SRAM_ISO caps\n"
    " *  - no per-SoC .bus_prot_blocks list; the bus-prot component is carried\n"
    " *    in the bp_cfg flags word, as in every other 6.12 SoC\n"
    " */\n")

for tok in ("ext_sram_iso", "MODEM_LEGACY_PWRSEQ", "MTK_SCPD_EXT_SRAM_ISO",
            "bus_prot_blocks_mt6765", "BUS_PROT_BLOCK_", "_BUS_PROT(INFRA,"):
    if tok in h:
        err.append("scpsys header: leftover 7.3.8 token %r" % tok)
wr(DST + "/drivers/pmdomain/mediatek/mt6765-pm-domains.h", h)
ok.append("scpsys: wrote mt6765-pm-domains.h (adapted to 6.12)")

PMD = DST + "/drivers/pmdomain/mediatek/mtk-pm-domains.c"
sub_once(PMD,
         '#include "mt6795-pm-domains.h"\n',
         '#include "mt6765-pm-domains.h"\n#include "mt6795-pm-domains.h"\n',
         "scpsys: include header")

sub_once(PMD,
         '\t{\n\t\t.compatible = "mediatek,mt6795-power-controller",\n',
         '\t{\n\t\t.compatible = "mediatek,mt6765-power-controller",\n'
         '\t\t.data = &mt6765_scpsys_data,\n'
         '\t},\n'
         '\t{\n\t\t.compatible = "mediatek,mt6795-power-controller",\n',
         "scpsys: of_match entry")

print("=== applied ===")
for m in ok:
    print("  ok   " + m)
print("=== errors ===")
if err:
    for m in err:
        print("  FAIL " + m)
    sys.exit(1)
print("  (none)")
PYEOF
