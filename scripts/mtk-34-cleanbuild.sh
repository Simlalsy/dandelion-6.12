#!/bin/bash
# Gold-standard acceptance: clean all build artifacts, then rebuild Image+dtbs from scratch.
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-cleanbuild.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1

log "=== saving .config before clean ==="
cp .config /tmp/ack-612.config.bak && log "  saved to /tmp/ack-612.config.bak"
log "  config lines: $(wc -l < .config)"

log ""
log "=== make clean ==="
make ARCH=arm64 LLVM=1 clean >>"$OUT" 2>&1
log "  clean rc=$?"
log "  Image present after clean? $(ls arch/arm64/boot/Image 2>/dev/null || echo 'no (good)')"

log ""
log "=== full rebuild: make ARCH=arm64 LLVM=1 -j16 Image dtbs ==="
date -Is
/usr/bin/time -f 'elapsed %E' make ARCH=arm64 LLVM=1 -j16 Image dtbs >>"$OUT" 2>&1
rc=$?
date -Is
log ""
log "rc=$rc"
if [ $rc -eq 0 ]; then
  log "RESULT: PASS (clean build)"
else
  log "RESULT: FAIL (clean build)"
  grep -n "Error [0-9]\|error:" "$OUT" | head -60 | tee -a "$OUT"
fi

log ""
log "=== artifacts ==="
ls -l arch/arm64/boot/Image | tee -a "$OUT"
ls -l arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dtb | tee -a "$OUT"

log ""
log "=== warnings from the 5 ported drivers (expect none) ==="
grep -nE "(mtk_wdt|mtk-cmdq-mailbox|mtk_iommu|mtk-sd|mtk-pm-domains|mt6765-pm-domains)" "$OUT" \
  | grep -iE "warn|error" | head -20 | tee -a "$OUT"
log "(end of driver-warning scan)"

log ""
log "=== any warning at all in the whole build? ==="
grep -c "warning:" "$OUT" | sed 's/^/  warning lines: /' | tee -a "$OUT"
echo "DONE rc=$rc"
