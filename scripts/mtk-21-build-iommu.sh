#!/bin/bash
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-iommu-build.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1
log "=== build drivers/iommu/mtk_iommu.o (W=1) ==="
make ARCH=arm64 LLVM=1 W=1 drivers/iommu/mtk_iommu.o >>"$OUT" 2>&1
rc=$?
log "rc=$rc"
if [ $rc -ne 0 ]; then
  log "--- errors ---"
  grep -n "error:" "$OUT" | head -40 | tee -a "$OUT"
  log "--- warnings ---"
  grep -n "warning:" "$OUT" | head -40 | tee -a "$OUT"
else
  log "BUILD OK"
  log "--- any warnings (should be none) ---"
  grep -n "warning:" "$OUT" | head -20 | tee -a "$OUT"
fi
echo "WROTE $OUT"
