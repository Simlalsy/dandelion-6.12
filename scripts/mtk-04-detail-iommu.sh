#!/bin/bash
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-detail3.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "=========== SCPSYS 6.12 bus_prot enum + macros ==========="
sed -n '/enum scpsys_bus_prot_block {/,/};/p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 BUS_PROT macros ---"
grep -n "define BUS_PROT\|define _BUS_PROT\|BUS_PROT_IGNORE\|SPM_MAX_BUS_PROT_DATA" "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 BUS_PROT macros ---"
grep -n "define BUS_PROT\|define _BUS_PROT\|BUS_PROT_IGNORE\|SPM_MAX_BUS_PROT_DATA" "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 bus_prot_data struct ---"
sed -n '/^struct scpsys_bus_prot_data {/,/^};/p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 bus_prot_data struct ---"
sed -n '/^struct scpsys_bus_prot_data {/,/^};/p' "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- PWR_STATUS_CONN / DISP / MFG / ISP / MFG_ASYNC defines where? ---"
grep -rn "define PWR_STATUS_CONN\|define PWR_STATUS_DISP\|define PWR_STATUS_MFG\|define PWR_STATUS_ISP\|define PWR_STATUS_MFG_ASYNC" "$DST/drivers/pmdomain/mediatek/" "$REF/drivers/pmdomain/mediatek/" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 of_match table full ---"
sed -n '620,665p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=========== IOMMU ==========="
log "--- 6.12 mtk_iommu_plat_data struct ---"
sed -n '/^struct mtk_iommu_plat_data {/,/^};/p' "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mtk_iommu_plat_data struct ---"
sed -n '/^struct mtk_iommu_plat_data {/,/^};/p' "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 enum mtk_iommu_plat ---"
sed -n '/^enum mtk_iommu_plat {/,/^};/p' "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 enum mtk_iommu_plat ---"
sed -n '/^enum mtk_iommu_plat {/,/^};/p' "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mt6765_data full ---"
sed -n '1700,1725p' "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mt6765_iommu_isr full (480-530) ---"
sed -n '478,530p' "$REF/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 existing isr signature for reference ---"
grep -n "static irqreturn_t mtk_iommu_isr\|static irqreturn_t mt.*_iommu_isr" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
