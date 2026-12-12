#!/bin/bash
# Verify the exact anchor text I plan to patch against, before patching.
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-anchors.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "=== wdt: mt6735 include line ==="
grep -n 'mediatek,mt6735-wdt.h' "$DST/drivers/watchdog/mtk_wdt.c" | cat -A | head -3 | sed 's/^/  /' | tee -a "$OUT"
log "=== wdt: mt6735 of_match line ==="
grep -n 'mediatek,mt6735-wdt"' "$DST/drivers/watchdog/mtk_wdt.c" | cat -A | sed 's/^/  /' | tee -a "$OUT"
log "=== gce: mt6779 of_match line ==="
grep -n 'mediatek,mt6779-gce' "$DST/drivers/mailbox/mtk-cmdq-mailbox.c" | cat -A | sed 's/^/  /' | tee -a "$OUT"
log "=== gce: gce_plat_mt6779 decl ==="
grep -n 'static const struct gce_plat gce_plat_mt6779' "$DST/drivers/mailbox/mtk-cmdq-mailbox.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== mmc: mt6779 of_match line ==="
grep -n 'mediatek,mt6779-mmc' "$DST/drivers/mmc/host/mtk-sd.c" | cat -A | sed 's/^/  /' | tee -a "$OUT"
log "=== mmc: mt6779_compat decl ==="
grep -n 'static const struct mtk_mmc_compatible mt6779_compat' "$DST/drivers/mmc/host/mtk-sd.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== scpsys: include line ==="
grep -n '#include "mt6795-pm-domains.h"' "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.c" | sed 's/^/  /' | tee -a "$OUT"
log "=== scpsys: mt6795 of_match block ==="
grep -n 'mediatek,mt6795-power-controller' -B 2 -A 2 "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.c" | cat -A | sed 's/^/  /' | tee -a "$OUT"
log "=== scpsys 6.12: bus prot sta_mask handling ==="
grep -n "bus_prot_sta_mask\|bus_prot_sta\b\|BUS_PROT_COMPONENT_INFRA" "$DST/drivers/pmdomain/mediatek/mtk-pm-domains.c" | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
