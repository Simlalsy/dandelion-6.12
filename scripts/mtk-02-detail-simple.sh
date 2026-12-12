#!/bin/bash
# Detail: struct definitions in 6.12 vs 7.3.8 for wdt / mmc / gce, plus mt6765 blocks in ref.
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-detail1.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "==================== WDT ===================="
log "--- 6.12 mtk_wdt_data struct + all _data instances ---"
grep -n "struct mtk_wdt_data" -A 12 "$DST/drivers/watchdog/mtk_wdt.c" | head -30 | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 all static const struct mtk_wdt_data ---"
grep -n "struct mtk_wdt_data .* = {" -A 8 "$DST/drivers/watchdog/mtk_wdt.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mt6765_data block ---"
sed -n '90,110p' "$REF/drivers/watchdog/mtk_wdt.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mtk_wdt_data struct ---"
grep -n "struct mtk_wdt_data" -A 12 "$REF/drivers/watchdog/mtk_wdt.c" | head -30 | sed 's/^/  /' | tee -a "$OUT"
log "--- reset header present in 6.12? ---"
ls -l "$DST/include/dt-bindings/reset/mediatek,mt6765-resets.h" 2>&1 | sed 's/^/  /' | tee -a "$OUT"
ls "$DST/include/dt-bindings/reset/" | grep -i 6765 | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 reset header TOPRGU_RST_NUM ---"
grep -n "TOPRGU_RST_NUM" "$REF/include/dt-bindings/reset/mediatek,mt6765-resets.h" 2>&1 | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 wdt of_match table ---"
grep -n "of_match" -A 20 "$DST/drivers/watchdog/mtk_wdt.c" | head -40 | sed 's/^/  /' | tee -a "$OUT"

log ""
log "==================== MMC ===================="
log "--- 6.12 mtk_mmc_compatible struct ---"
grep -n "struct mtk_mmc_compatible {" -A 45 "$DST/drivers/mmc/host/mtk-sd.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mt6765_compat block (555-600) ---"
sed -n '555,600p' "$REF/drivers/mmc/host/mtk-sd.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 mtk_mmc_compatible struct ---"
grep -n "struct mtk_mmc_compatible {" -A 50 "$REF/drivers/mmc/host/mtk-sd.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 existing compat instances (names only) ---"
grep -n "static const struct mtk_mmc_compatible .* = {" "$DST/drivers/mmc/host/mtk-sd.c" | sed 's/^/  /' | tee -a "$OUT"

log ""
log "==================== GCE / mailbox ===================="
log "--- 6.12 gce_plat struct ---"
grep -n "struct gce_plat {" -A 15 "$DST/drivers/mailbox/mtk-cmdq-mailbox.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 gce_plat_mt6765 block ---"
sed -n '885,915p' "$REF/drivers/mailbox/mtk-cmdq-mailbox.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 7.3.8 gce_plat struct ---"
grep -n "struct gce_plat {" -A 20 "$REF/drivers/mailbox/mtk-cmdq-mailbox.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 existing gce_plat instances ---"
grep -n "static const struct gce_plat .* = {" -A 10 "$DST/drivers/mailbox/mtk-cmdq-mailbox.c" | sed 's/^/  /' | tee -a "$OUT"
log "--- 6.12 of_match tail ---"
grep -n "mtk_cmdq_of_match" -A 15 "$DST/drivers/mailbox/mtk-cmdq-mailbox.c" | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
