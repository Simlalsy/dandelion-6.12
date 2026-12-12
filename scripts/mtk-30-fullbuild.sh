#!/bin/bash
# Full acceptance build: Image + dtbs, exactly as the task's pass criterion states.
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-fullbuild.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1

log "=== make ARCH=arm64 LLVM=1 -j16 Image dtbs ==="
date -Is
/usr/bin/time -f 'elapsed %E' make ARCH=arm64 LLVM=1 -j16 Image dtbs >>"$OUT" 2>&1
rc=$?
date -Is
log ""
log "rc=$rc"
if [ $rc -eq 0 ]; then
  log "RESULT: PASS"
else
  log "RESULT: FAIL"
  log "--- errors ---"
  grep -n "Error [0-9]\|error:" "$OUT" | head -60 | tee -a "$OUT"
fi
log ""
log "=== artifacts ==="
ls -l arch/arm64/boot/Image | tee -a "$OUT"
ls -l arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dtb 2>&1 | tee -a "$OUT"
log ""
log "=== warnings from the 5 ported drivers (expect none) ==="
grep -n "mtk_wdt\|mtk-cmdq-mailbox\|mtk_iommu\|mtk-sd\|mtk-pm-domains\|mt6765-pm-domains" "$OUT" \
  | grep -i "warn\|error" | head -20 | tee -a "$OUT"
log "(end)"
echo "DONE rc=$rc"
