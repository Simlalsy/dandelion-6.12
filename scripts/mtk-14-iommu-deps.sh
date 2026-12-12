#!/bin/bash
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-iommu-deps.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "=== 6.12: str_write_read present? ==="
grep -n "str_write_read" "$DST/drivers/iommu/mtk_iommu.c" || log "  ABSENT in 6.12"
log "=== 7.3.8: str_write_read def ==="
grep -n "str_write_read" "$REF/drivers/iommu/mtk_iommu.c" | head -3 | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12: mtk_iommu_map signature ==="
grep -n "static int mtk_iommu_map" -A 8 "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 6.12: domain->geometry / aperture used anywhere? ==="
grep -n "geometry" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== 7.3.8: geometry in mtk_iommu_map only? ==="
grep -n "geometry" "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== 6.12: domain alloc oas assignment ==="
grep -n "dom->cfg.oas\|dom->cfg = " -A 12 "$DST/drivers/iommu/mtk_iommu.c" | sed -n '1,40p' | sed 's/^/  /' | tee -a "$OUT"
log ""
log "=== 6.12: mtk_iommu_resume (1450-1500) ==="
awk 'NR>=1470 && NR<=1505 {printf "%5d  %s\n", NR, $0}' "$DST/drivers/iommu/mtk_iommu.c" | tee -a "$OUT"
log ""
log "=== 6.12: REG_MMU_PT_BASE_ADDR + arm_v7s_cfg.ttbr ==="
grep -n "REG_MMU_PT_BASE_ADDR\|arm_v7s_cfg.ttbr" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "=== 6.12: F_MMU_INT_ID_LARB_ID / PORT_ID ==="
grep -n "define F_MMU_INT_ID_LARB_ID\|define F_MMU_INT_ID_PORT_ID" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "=== 6.12: bank_data struct ==="
sed -n '/^struct mtk_iommu_bank_data {/,/^};/p' "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "=== 6.12: is there already a 'static void' style config fn + where hw_init is ==="
awk 'NR>=1030 && NR<=1050 {printf "%5d  %s\n", NR, $0}' "$DST/drivers/iommu/mtk_iommu.c" | tee -a "$OUT"
echo "WROTE $OUT"
