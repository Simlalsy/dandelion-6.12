#!/bin/bash
# Port MT6765 support into drivers/iommu/mtk_iommu.c (6.12).
# 7.3.8 and 6.12 share the same bank-based time, so the hooks line up 1:1; the
# only API difference is str_write_read(), which 6.12 inlines as a ternary.
exec python3 - <<'PYEOF'
import sys

P = "/root/src/ack-6.12/drivers/iommu/mtk_iommu.c"
ok, err = [], []

def rd(p):
    with open(p, "r", encoding="utf-8", errors="surrogateescape") as f:
        return f.read()

def wr(p, t):
    with open(p, "w", encoding="utf-8", errors="surrogateescape") as f:
        f.write(t)

def sub_once(old, new, label):
    t = rd(P)
    n = t.count(old)
    if n != 1:
        err.append("%s: anchor found %d times (want 1)" % (label, n))
        return False
    wr(P, t.replace(old, new, 1))
    ok.append(label)
    return True

# ---- 1. enum: M4U_MT6765 --------------------------------------------------
sub_once("\tM4U_MT2712,\n\tM4U_MT6779,\n",
         "\tM4U_MT2712,\n\tM4U_MT6765,\n\tM4U_MT6779,\n",
         "enum M4U_MT6765")

# ---- 2. register definitions --------------------------------------------
sub_once("#define F_INVLD_EN1				BIT(1)\n",
         "#define F_INVLD_EN1				BIT(1)\n"
         "\n"
         "#define REG_MMU_DUMMY_MT6765			0x044\n"
         "#define F_MMU_IDLE_ENABLE_MT6765			BIT(0)\n",
         "regs: DUMMY_MT6765")

sub_once("#define F_MMU_WR_THROT_DIS_MASK			(BIT(5) | BIT(21))\n",
         "#define F_MMU_WR_THROT_DIS_MASK			(BIT(5) | BIT(21))\n"
         "#define F_MMU_WR_THROT_DIS_MASK_MT6765		GENMASK(11, 10)\n",
         "regs: WR_THROT mask MT6765")

sub_once("#define REG_MMU_CTRL_REG			0x110\n",
         "#define REG_MMU_COHERENCE_EN_MT6765		0x080\n"
         "#define REG_MMU_IN_ORDER_WR_EN_MT6765		0x084\n"
         "#define REG_MMU_TABLE_WALK_DIS_MT6765		0x088\n"
         "\n"
         "#define REG_MMU_CTRL_REG			0x110\n",
         "regs: COHERENCE/IN_ORDER/TABLE_WALK")

sub_once("#define REG_MMU_FAULT_ST1			0x134\n",
         "#define REG_MMU_L2_FAULT_ST_MT6765		0x130\n"
         "#define F_L2_TABLE_WALK_FAULT_MT6765		BIT(1)\n"
         "#define REG_MMU_TBWALK_FAULT_VA_MT6765		0x138\n"
         "\n"
         "#define REG_MMU_FAULT_ST1			0x134\n",
         "regs: L2 fault status")

# ---- 3. mt6765_iommu_config(), placed just before mtk_iommu_hw_init -------
CONFIG_FN = """/*
 * MT6765 needs its coherence / in-order-write / table-walk knobs set up after
 * the generic init and after every resume. TABLE_WALK_DIS must come last: it
 * re-enables the native table walker, so the page-table root has to be in
 * REG_MMU_PT_BASE_ADDR by then.
 */
static void mt6765_iommu_config(void __iomem *base)
{
\tu32 regval;

\twritel_relaxed(3, base + REG_MMU_COHERENCE_EN_MT6765);
\twritel_relaxed(0, base + REG_MMU_IN_ORDER_WR_EN_MT6765);
\tregval = readl_relaxed(base + REG_MMU_DUMMY_MT6765);
\twritel_relaxed(regval & ~F_MMU_IDLE_ENABLE_MT6765,
\t\t       base + REG_MMU_DUMMY_MT6765);
\t/* The page-table root must already be installed. */
\twritel_relaxed(0, base + REG_MMU_TABLE_WALK_DIS_MT6765);
}

"""
sub_once("static int mtk_iommu_hw_init(const struct mtk_iommu_data *data, unsigned int bankid)\n{\n\tconst struct mtk_iommu_bank_data *bankx",
         CONFIG_FN + "static int mtk_iommu_hw_init(const struct mtk_iommu_data *data, unsigned int bankid)\n{\n\tconst struct mtk_iommu_bank_data *bankx",
         "mt6765_iommu_config()")

# ---- 4. mt6765_iommu_isr() + dispatcher ---------------------------------
ISR_FN = """/*
 * MT6765 reports faults differently from the older M4Us: both MMU slaves carry
 * a 7-bit status field in REG_MMU_FAULT_ST1, FIFO/other non-translation faults
 * have no VA/PA registers, and there is an L2 table-walk fault status on top.
 * The generic ISR only looks at slave 0/1 as a pair, so give MT6765 its own.
 */
static irqreturn_t mt6765_iommu_isr(struct mtk_iommu_bank_data *bank)
{
\tstruct mtk_iommu_data *data = bank->parent_data;
\tstruct mtk_iommu_domain *dom = bank->m4u_dom;
\tvoid __iomem *base = bank->base;
\tu32 va[2] = {}, pa[2] = {}, id[2] = {};
\tu32 main, l2, walk = 0, regval, state;
\tunsigned int i, larb, port;
\tbool layer, write;

\tl2 = readl_relaxed(base + REG_MMU_L2_FAULT_ST_MT6765);
\tmain = readl_relaxed(base + REG_MMU_FAULT_ST1);
\tif (!main && !l2)
\t\treturn IRQ_NONE;

\tif (l2 & F_L2_TABLE_WALK_FAULT_MT6765)
\t\twalk = readl_relaxed(base + REG_MMU_TBWALK_FAULT_VA_MT6765);

\t/* Capture both slaves before the global clear or a client callback. */
\tfor (i = 0; i < ARRAY_SIZE(va); i++) {
\t\tif (!(main & BIT(i * 7)))
\t\t\tcontinue;
\t\tva[i] = readl_relaxed(base + REG_MMU0_FAULT_VA + i * 8);
\t\tpa[i] = readl_relaxed(base + REG_MMU0_INVLD_PA + i * 8);
\t\tid[i] = readl_relaxed(base + REG_MMU0_INT_ID + i * 4);
\t}

\t/* A fault arriving during reporting must remain pending for the next IRQ. */
\tregval = readl_relaxed(base + REG_MMU_INT_CONTROL0);
\twritel_relaxed(regval | F_INT_CLR_BIT, base + REG_MMU_INT_CONTROL0);
\t/* Complete the posted clear before callbacks can trigger more DMA. */
\treadl(base + REG_MMU_INT_CONTROL0);

\tif (l2 & F_L2_TABLE_WALK_FAULT_MT6765)
\t\tdev_err_ratelimited(bank->parent_dev,
\t\t\t\t    "L2 fault status=0x%x table-walk VA register=0x%x\\n",
\t\t\t\t    l2, walk);
\telse if (l2)
\t\tdev_err_ratelimited(bank->parent_dev, "L2 fault status=0x%x\\n", l2);

\tfor (i = 0; i < ARRAY_SIZE(va); i++) {
\t\tstate = (main >> (i * 7)) & F_REG_MMU0_FAULT_MASK;
\t\t/* FIFO and other main faults do not identify a translation request. */
\t\tregval = state & ~BIT(0);
\t\tif (regval)
\t\t\tdev_err_ratelimited(bank->parent_dev,
\t\t\t\t\t    "MMU%u non-translation fault status=0x%x\\n",
\t\t\t\t\t    i, regval);
\t\tif (!(state & BIT(0)))
\t\t\tcontinue;

\t\tlayer = va[i] & F_MMU_FAULT_VA_LAYER_BIT;
\t\twrite = va[i] & F_MMU_FAULT_VA_WRITE_BIT;
\t\tva[i] &= F_MMU_INVAL_VA_31_12_MASK;
\t\tlarb = F_MMU_INT_ID_LARB_ID(id[i]);
\t\tport = F_MMU_INT_ID_PORT_ID(id[i]);

\t\tif (!dom || report_iommu_fault(&dom->domain, bank->parent_dev, va[i],
\t\t\t\t\t       write ? IOMMU_FAULT_WRITE : IOMMU_FAULT_READ))
\t\t\tdev_err_ratelimited(bank->parent_dev,
\t\t\t\t\t    "fault type=0x%x iova=0x%llx pa=0x%llx master=0x%x(larb=%d port=%d) layer=%d %s\\n",
\t\t\t\t\t    main, (u64)va[i], (u64)pa[i], id[i], larb, port,
\t\t\t\t\t    layer, write ? "write" : "read");
\t}

\tstate = main & ~(F_REG_MMU0_FAULT_MASK | F_REG_MMU1_FAULT_MASK);
\tif (state)
\t\tdev_err_ratelimited(bank->parent_dev, "Unexpected main fault status=0x%x\\n",
\t\t\t\t    state);

\tmtk_iommu_tlb_flush_all(data);
\treturn IRQ_HANDLED;
}

"""
sub_once("static irqreturn_t mtk_iommu_isr(int irq, void *dev_id)\n{",
         ISR_FN + "static irqreturn_t mtk_iommu_isr(int irq, void *dev_id)\n{",
         "mt6765_iommu_isr()")

sub_once("\tbool layer, write;\n\n\t/* Read error info from registers */\n",
         "\tbool layer, write;\n"
         "\n"
         "\tif (plat_data->m4u_plat == M4U_MT6765)\n"
         "\t\treturn mt6765_iommu_isr(bank);\n"
         "\n"
         "\t/* Read error info from registers */\n",
         "mtk_iommu_isr: MT6765 dispatch")

# ---- 5. 34-bit output address size --------------------------------------
sub_once("\tif (MTK_IOMMU_HAS_FLAG(data->plat_data, HAS_4GB_MODE))\n"
         "\t\tdom->cfg.oas = data->enable_4GB ? 33 : 32;\n"
         "\telse\n"
         "\t\tdom->cfg.oas = 35;\n",
         "\tif (MTK_IOMMU_HAS_FLAG(data->plat_data, HAS_4GB_MODE))\n"
         "\t\tdom->cfg.oas = data->enable_4GB ? 33 : 32;\n"
         "\telse if (data->plat_data->m4u_plat == M4U_MT6765)\n"
         "\t\tdom->cfg.oas = 34;\n"
         "\telse\n"
         "\t\tdom->cfg.oas = 35;\n",
         "domain_alloc: MT6765 oas=34")

# ---- 6. attach: root before walker, tlb flush after ---------------------
sub_once("\t\tret = mtk_iommu_hw_init(data, bankid);\n"
         "\t\tif (ret) {\n"
         "\t\t\tpm_runtime_put(m4udev);\n"
         "\t\t\tgoto err_unlock;\n"
         "\t\t}\n"
         "\t\tbank->m4u_dom = dom;\n"
         "\t\twritel(dom->cfg.arm_v7s_cfg.ttbr, bank->base + REG_MMU_PT_BASE_ADDR);\n"
         "\n"
         "\t\tpm_runtime_put(m4udev);\n",
         "\t\t/* Establish the root before enabling the native table walker. */\n"
         "\t\tif (data->plat_data->m4u_plat == M4U_MT6765)\n"
         "\t\t\twritel(dom->cfg.arm_v7s_cfg.ttbr,\n"
         "\t\t\t       bank->base + REG_MMU_PT_BASE_ADDR);\n"
         "\n"
         "\t\tret = mtk_iommu_hw_init(data, bankid);\n"
         "\t\tif (ret) {\n"
         "\t\t\tpm_runtime_put(m4udev);\n"
         "\t\t\tgoto err_unlock;\n"
         "\t\t}\n"
         "\t\tbank->m4u_dom = dom;\n"
         "\t\twritel(dom->cfg.arm_v7s_cfg.ttbr, bank->base + REG_MMU_PT_BASE_ADDR);\n"
         "\t\tif (data->plat_data->m4u_plat == M4U_MT6765)\n"
         "\t\t\tmtk_iommu_tlb_flush_all(data);\n"
         "\n"
         "\t\tpm_runtime_put(m4udev);\n",
         "attach: MT6765 ttbr + tlb flush")

# ---- 7. map: reject out-of-range batches ---------------------------------
sub_once("\tstruct mtk_iommu_domain *dom = to_mtk_domain(domain);\n"
         "\n"
         "\t/* The \"4GB mode\" M4U physically can not use the lower remap of Dram. */\n",
         "\tstruct mtk_iommu_domain *dom = to_mtk_domain(domain);\n"
         "\n"
         "\tif (dom->bank->parent_data->plat_data->m4u_plat == M4U_MT6765) {\n"
         "\t\tu64 iova_limit = domain->geometry.aperture_end + 1;\n"
         "\t\tu64 pa_limit = BIT_ULL(dom->cfg.oas);\n"
         "\n"
         "\t\tif (!pgsize || !pgcount)\n"
         "\t\t\treturn -EINVAL;\n"
         "\t\t/* Validate the whole batch without overflowing its byte count. */\n"
         "\t\tif (iova < domain->geometry.aperture_start || iova >= iova_limit ||\n"
         "\t\t    paddr >= pa_limit || pgcount > (iova_limit - iova) / pgsize ||\n"
         "\t\t    pgcount > (pa_limit - paddr) / pgsize)\n"
         "\t\t\treturn -ERANGE;\n"
         "\t}\n"
         "\n"
         "\t/* The \"4GB mode\" M4U physically can not use the lower remap of Dram. */\n",
         "map: MT6765 range validation")

# ---- 8. hw_init: throttle mask variant ----------------------------------
sub_once("\t\tregval = readl_relaxed(bank0->base + REG_MMU_WR_LEN_CTRL);\n"
         "\t\tregval &= ~F_MMU_WR_THROT_DIS_MASK;\n"
         "\t\twritel_relaxed(regval, bank0->base + REG_MMU_WR_LEN_CTRL);\n",
         "\t\tregval = readl_relaxed(bank0->base + REG_MMU_WR_LEN_CTRL);\n"
         "\t\tif (data->plat_data->m4u_plat == M4U_MT6765)\n"
         "\t\t\tregval &= ~F_MMU_WR_THROT_DIS_MASK_MT6765;\n"
         "\t\telse\n"
         "\t\t\tregval &= ~F_MMU_WR_THROT_DIS_MASK;\n"
         "\t\twritel_relaxed(regval, bank0->base + REG_MMU_WR_LEN_CTRL);\n",
         "hw_init: MT6765 throttle mask")

# ---- 9. hw_init: apply mt6765 config ------------------------------------
sub_once("\twritel_relaxed(regval, bank0->base + REG_MMU_MISC_CTRL);\n"
         "\n"
         "\t/* Independent settings for each bank */\n",
         "\twritel_relaxed(regval, bank0->base + REG_MMU_MISC_CTRL);\n"
         "\n"
         "\tif (data->plat_data->m4u_plat == M4U_MT6765)\n"
         "\t\tmt6765_iommu_config(bank0->base);\n"
         "\n"
         "\t/* Independent settings for each bank */\n",
         "hw_init: MT6765 config call")

# ---- 10. runtime_resume: re-apply mt6765 config -------------------------
sub_once("\t} while (++i < data->plat_data->banks_num);\n"
         "\n"
         "\t/*\n"
         "\t * Users may allocate dma buffer before they call pm_runtime_get,\n",
         "\t} while (++i < data->plat_data->banks_num);\n"
         "\n"
         "\tif (data->plat_data->m4u_plat == M4U_MT6765 && data->bank[0].m4u_dom)\n"
         "\t\tmt6765_iommu_config(data->bank[0].base);\n"
         "\n"
         "\t/*\n"
         "\t * Users may allocate dma buffer before they call pm_runtime_get,\n",
         "runtime_resume: MT6765 config call")

# ---- 11. plat data + of_match -------------------------------------------
MT6765_DATA = """static const struct mtk_iommu_plat_data mt6765_data = {
\t.m4u_plat\t= M4U_MT6765,
\t.flags\t\t= MTK_IOMMU_TYPE_MM | RESET_AXI | WR_THROT_EN,
\t.inv_sel_reg\t= REG_MMU_INV_SEL_GEN1,
\t.banks_num\t= 1,
\t.banks_enable\t= {true},
\t.iova_region\t= single_domain,
\t.iova_region_nr\t= ARRAY_SIZE(single_domain),
\t.larbid_remap\t= {{0}, {1}, {2}, {3}},
};

"""
sub_once("static const struct mtk_iommu_plat_data mt2712_data = {",
         MT6765_DATA + "static const struct mtk_iommu_plat_data mt2712_data = {",
         "mt6765_data")

sub_once('\t{ .compatible = "mediatek,mt2712-m4u", .data = &mt2712_data},\n',
         '\t{ .compatible = "mediatek,mt6765-m4u", .data = &mt6765_data},\n'
         '\t{ .compatible = "mediatek,mt2712-m4u", .data = &mt2712_data},\n',
         "of_match entry")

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
