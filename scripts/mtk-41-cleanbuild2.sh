#!/bin/bash
# Clean rebuild, with the host-tool bootstrap done serially first.
# The previous clean run died at `scripts/basic/fixdep: Permission denied`
# (126 = not executable) while bootstrapping host tools under -j16 on a VM
# reporting "swiotlb buffer is full" IO pressure. Nothing of the sort touches
# driver code, so bootstrap serially and then parallelise the real build.
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-cleanbuild2.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1

log "=== step 1: serial host-tool bootstrap ==="
make ARCH=arm64 LLVM=1 -j1 prepare scripts >>"$OUT" 2>&1
rc1=$?
log "  bootstrap rc=$rc1"
if [ $rc1 -ne 0 ]; then
  log "  --- tail ---"
  tail -20 "$OUT" | sed 's/^/  /' | tee -a "$OUT"
fi

log ""
log "=== step 2: host tools are executable now? ==="
for t in scripts/basic/fixdep scripts/kconfig/conf arch/arm64/tools/gen-hyprel; do
  if [ -x "$t" ]; then log "  OK   $t"; else log "  MISS $t"; fi
done

log ""
log "=== step 3: full build -j16 Image dtbs ==="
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
ls -l arch/arm64/boot/Image 2>&1 | tee -a "$OUT"
ls -l arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dtb 2>&1 | tee -a "$OUT"

log ""
log "=== warnings from the 5 ported drivers ==="
grep -nE "(mtk_wdt|mtk-cmdq-mailbox|mtk_iommu|mtk-sd|mtk-pm-domains|mt6765-pm-domains)" "$OUT" \
  | grep -iE "warn|error" | head -20 | tee -a "$OUT"
log "(end of driver-warning scan)"
log "  total warning lines in build: $(grep -c 'warning:' "$OUT")"
echo "DONE rc=$rc"
