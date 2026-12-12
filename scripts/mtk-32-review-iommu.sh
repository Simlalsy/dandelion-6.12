#!/bin/bash
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-diff-iommu.txt
: > "$OUT"
cd "$DST" || exit 1
git diff -U2 -- drivers/iommu/mtk_iommu.c | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
