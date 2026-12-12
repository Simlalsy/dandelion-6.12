#!/bin/bash
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-iommu-sites.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "############ 7.3.8 iommu: every M4U_MT6765 usage with context ############"
for ln in 570 774 856 866 916; do
  log ""
  log "===== around ref line $ln ====="
  s=$((ln-14)); e=$((ln+14))
  awk -v s=$s -v e=$e 'NR>=s && NR<=e {printf "%5d  %s\n", NR, $0}' "$REF/drivers/iommu/mtk_iommu.c" | tee -a "$OUT"
done

log ""
log "############ 7.3.8 resume area around 1675-1695 ############"
awk 'NR>=1670 && NR<=1695 {printf "%5d  %s\n", NR, $0}' "$REF/drivers/iommu/mtk_iommu.c" | tee -a "$OUT"

log ""
log "############ 7.3.8 mtk_iommu_isr dispatcher (already seen) + full mt6765 isr ############"
awk 'NR>=484 && NR<=575 {printf "%5d  %s\n", NR, $0}' "$REF/drivers/iommu/mtk_iommu.c" | tee -a "$OUT"

log ""
log "############ 6.12 iommu: suspend/resume + tlb flush call sites ############"
grep -n "mtk_iommu_resume\|mtk_iommu_suspend\|mtk_iommu_hw_init\|static int mtk_iommu_probe" "$DST/drivers/iommu/mtk_iommu.c" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "############ 6.12 iommu: around 740-760 (hw_init caller) ############"
awk 'NR>=735 && NR<=765 {printf "%5d  %s\n", NR, $0}' "$DST/drivers/iommu/mtk_iommu.c" | tee -a "$OUT"
echo "WROTE $OUT"
