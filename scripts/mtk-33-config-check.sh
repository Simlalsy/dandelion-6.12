#!/bin/bash
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-config-check.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1

log "=== relevant config symbols in the built .config ==="
for s in CONFIG_MTK_IOMMU CONFIG_MTK_IOMMU_MM CONFIG_MTK_CMDQ CONFIG_MTK_MMC \
         CONFIG_MTK_WATCHDOG CONFIG_MTK_PM_DOMAINS CONFIG_MTK_SCPSYS; do
  printf '  %-26s ' "$s"
  grep -E "^$s=|^# $s is not set" .config || echo "(absent)"
done | tee -a "$OUT"

log ""
log "=== are the 5 objects present and newer than their sources? ==="
for o in drivers/iommu/mtk_iommu.o \
         drivers/mailbox/mtk-cmdq-mailbox.o \
         drivers/mmc/host/mtk-sd.o \
         drivers/watchdog/mtk_wdt.o \
         drivers/pmdomain/mediatek/mtk-pm-domains.o; do
  if [ -f "$o" ]; then
    s=$(echo "$o" | sed 's/\.o$/.c/')
    printf '  %-46s obj=%s src=%s\n' "$o" "$(date -r "$o" +%H:%M:%S)" "$(date -r "$s" +%H:%M:%S)" | tee -a "$OUT"
  else
    echo "  $o  MISSING (driver not enabled in this config)" | tee -a "$OUT"
  fi
done

log ""
log "=== are the mt6765 symbols actually in vmlinux? ==="
for sym in mt6765_data mt6765_compat gce_plat_mt6765 mt6765_scpsys_data mt6765_iommu_config mt6765_iommu_isr; do
  printf '  %-24s ' "$sym"
  if nm vmlinux 2>/dev/null | grep -qw "$sym"; then
    nm vmlinux | grep -w "$sym" | head -1
  else
    echo "not in vmlinux"
  fi
done | tee -a "$OUT"

log ""
log "=== built-in.a membership for the 5 drivers ==="
for d in drivers/iommu drivers/mailbox drivers/mmc/host drivers/watchdog drivers/pmdomain/mediatek; do
  printf '  %-32s ' "$d/built-in.a"
  if [ -f "$d/built-in.a" ] && ar t "$d/built-in.a" 2>/dev/null | grep -qE "mtk_iommu|mtk-cmdq|mtk-sd|mtk_wdt|mtk-pm-domains"; then
    ar t "$d/built-in.a" | grep -E "mtk_iommu|mtk-cmdq|mtk-sd|mtk_wdt|mtk-pm-domains" | sed 's/^/    IN: /'
  else
    echo "(not listed)"
  fi
done | tee -a "$OUT"
echo "WROTE $OUT"
