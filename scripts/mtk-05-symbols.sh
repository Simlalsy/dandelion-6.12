#!/bin/bash
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-detail4.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "=== 6.12 mtk_wdt.c includes (reset bindings?) ==="
grep -n "#include" "$DST/drivers/watchdog/mtk_wdt.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 7.3.8 mtk_wdt.c includes ==="
grep -n "#include" "$REF/drivers/watchdog/mtk_wdt.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12 mtk_wdt.c of_match table head ==="
grep -n "static const struct of_device_id" -A 8 "$DST/drivers/watchdog/mtk_wdt.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12 mtk_wdt.c of_match: first entries ==="
sed -n '/static const struct of_device_id mtk_wdt_dt_ids/,/^};/p' "$DST/drivers/watchdog/mtk_wdt.c" | head -12 | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12 BUS_PROT_COMPONENT enum ==="
grep -n "BUS_PROT_COMPONENT" "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12 _BUS_PROT def (56-80) ==="
sed -n '44,80p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "=== 7.3.8 _BUS_PROT def (85-115) ==="
sed -n '85,115p' "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12 iommu: flags / single_domain / INV_SEL ==="
grep -n "define RESET_AXI\|define WR_THROT_EN\|define MTK_IOMMU_TYPE_MM\|single_domain\[\]\|REG_MMU_INV_SEL_GEN1\|define HAS_4GB_MODE" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12 iommu: where inv_sel / WR_THROT handled in probe ==="
grep -n "WR_THROT_EN\|inv_sel_reg\|RESET_AXI" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 7.3.8 iommu: same ==="
grep -n "WR_THROT_EN\|inv_sel_reg\|RESET_AXI" "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12 iommu probe tail: mt8195_data block for comparison ==="
sed -n '/static const struct mtk_iommu_plat_data mt8365_data/,/^};/p' "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12 iommu of_match tail ==="
sed -n '/static const struct of_device_id mtk_iommu_of_ids/,/^};/p' "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
