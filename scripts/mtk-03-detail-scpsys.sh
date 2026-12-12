#!/bin/bash
# Detail part 2: scpsys domain_data struct + caps flags, iommu plat_data, mmc top_base usage
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-detail2.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "==================== SCPSYS ===================="
log "--- 6.12 scpsys_domain_data struct ---"
sed -n '/^struct scpsys_domain_data {/,/^};/p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 scpsys_domain_data struct ---"
sed -n '/^struct scpsys_domain_data {/,/^};/p' "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "--- 6.12 scpsys SoC data struct ---"
sed -n '/^struct scpsys_soc_data {/,/^};/p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 scpsys SoC data struct ---"
sed -n '/^struct scpsys_soc_data {/,/^};/p' "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "--- caps / flags enum in 6.12 ---"
grep -n "MTK_SCPD_\|BUS_PROT_BLOCK_\|enum scpsys_bus_prot_block" "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "--- caps / flags enum in 7.3.8 ---"
grep -n "MTK_SCPD_\|BUS_PROT_BLOCK_\|enum scpsys_bus_prot_block" "$REF/drivers/pmdomain/mediatek/mtk-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "--- FULL 7.3.8 mt6765-pm-domains.h ---"
cat "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | sed 's/^/  /' | tee -a "$OUT"
log ""
log "--- 6.12 mtk-pm-domains.c includes + of_match ---"
sed -n '1,40p' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.c" | sed 's/^/  /' | tee -a "$OUT"
grep -n "of_match\|mt8188_scpsys_data\b" "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "==================== MMC top_base ===================="
grep -n "top_base\|needs_top_base" "$DST/drivers/mmc/host/mtk-sd.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- MSDC_PAD_TUNE0 in 6.12? ---"
grep -n "MSDC_PAD_TUNE0\|MSDC_PAD_TUNE\b" "$DST/drivers/mmc/host/mtk-sd.c" | head -10 | sed 's/^/  /' | tee -a "$OUT"

echo "WROTE $OUT"
