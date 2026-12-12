#!/bin/bash
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-detail5.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "=== 7.3.8 mtk-pm-domains.h lines 60-120 (macros) ==="
sed -n '60,120p' "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | cat -n | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 7.3.8 scpsys_probe: how bus_prot_blocks is used ==="
grep -n "bus_prot_blocks\|num_bus_prot_blocks\|bus_prot_block\b" "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12 iommu ISR region (440-560) ==="
sed -n '440,560p' "$DST/drivers/iommu/mtk_iommu.c" | cat -n | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12 iommu: REG defines 40-110 ==="
sed -n '40,110p' "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 7.3.8 iommu: REG defines 40-115 ==="
sed -n '40,115p' "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 7.3.8 mt6765_iommu_config full (1185-1210) ==="
sed -n '1180,1215p' "$REF/drivers/iommu/mtk_iommu.c" | cat -n | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 7.3.8 context around 1230-1270 (WR_THROT + config call) ==="
sed -n '1225,1275p' "$REF/drivers/iommu/mtk_iommu.c" | cat -n | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12 context around 1060-1095 (WR_THROT + RESET_AXI in probe) ==="
sed -n '1055,1100p' "$DST/drivers/iommu/mtk_iommu.c" | cat -n | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12 iommu_resume / where 7.3.8 line1684 lives ==="
grep -n "static int mtk_iommu_resume\|static int mtk_iommu_suspend\|mtk_iommu_hw_init" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
grep -n "static int mtk_iommu_resume\|mtk_iommu_hw_init" "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
