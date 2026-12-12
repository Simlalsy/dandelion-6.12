#!/bin/bash
# Analyze structure differences between 6.12 (ACK) and 7.3.8 (rabbit-r1) for the 5 drivers.
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-analyze.txt

: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

FILES="drivers/pmdomain/mediatek/mtk-pm-domains.c
drivers/mailbox/mtk-cmdq-mailbox.c
drivers/iommu/mtk_iommu.c
drivers/mmc/host/mtk-sd.c
drivers/watchdog/mtk_wdt.c"

log "=========================================="
log " 6.12 vs 7.3.8 driver diff analysis"
log "=========================================="

for f in $FILES; do
  log ""
  log "############ $f ############"
  if [ ! -f "$REF/$f" ]; then log "  REF MISSING"; continue; fi
  if [ ! -f "$DST/$f" ]; then log "  DST MISSING"; continue; fi
  log "  ref lines : $(wc -l < "$REF/$f")"
  log "  dst lines : $(wc -l < "$DST/$f")"
  log "  -- mt6765 hits in REF --"
  grep -n "mt6765\|MT6765" "$REF/$f" | head -60 | sed 's/^/    /' | tee -a "$OUT"
  log "  -- mt6765 hits in DST (should be none) --"
  grep -n "mt6765\|MT6765" "$DST/$f" | head -20 | sed 's/^/    /' | tee -a "$OUT"
done

log ""
log "############ unified diff stat (ref -> dst) ############"
for f in $FILES; do
  log "--- $f ---"
  diff -u "$DST/$f" "$REF/$f" 2>/dev/null | diffstat -q 2>/dev/null || \
    diff -u "$DST/$f" "$REF/$f" 2>/dev/null | grep -c '^[+-]' | sed 's/^/  changed lines: /'
done

log ""
log "############ mt6765-pm-domains.h ############"
ls -l "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" 2>&1 | tee -a "$OUT"
head -40 "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" 2>&1 | sed 's/^/  /' | tee -a "$OUT"

log ""
log "############ what pmdomain headers exist in DST ############"
ls "$DST/drivers/pmdomain/mediatek/" | tee -a "$OUT"

echo "WROTE $OUT"
