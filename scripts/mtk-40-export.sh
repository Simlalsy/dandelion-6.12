#!/bin/bash
# Export the driver patches and collect the final numbers for the report.
DST=/root/src/ack-6.12
OUTDIR=/mnt/e/dandelion-6.12/out
mkdir -p "$OUTDIR"
cd "$DST" || exit 1

# The scpsys header is a new file, so plain `git diff` would drop it. Mark it
# intent-to-add so the requested `git diff` export is actually complete.
git add -N drivers/pmdomain/mediatek/mt6765-pm-domains.h

# 1) exactly what the task asks for: the whole working-tree diff.
git diff > "$OUTDIR/mt6765-driver-patches.patch"

# 2) a focused patch with only this task's six files (5 drivers + the header).
git diff -- drivers/iommu/mtk_iommu.c \
               drivers/mailbox/mtk-cmdq-mailbox.c \
               drivers/mmc/host/mtk-sd.c \
               drivers/watchdog/mtk_wdt.c \
               drivers/pmdomain/mediatek/mtk-pm-domains.c \
               drivers/pmdomain/mediatek/mt6765-pm-domains.h \
        > "$OUTDIR/mt6765-driver-only.patch"

echo "=== full patch: files touched ==="
grep '^+++ ' "$OUTDIR/mt6765-driver-patches.patch" | sed 's/^/  /'
echo
echo "=== full patch size ==="
ls -l "$OUTDIR/mt6765-driver-patches.patch" | sed 's/^/  /'
echo
echo "=== driver-only patch: diffstat ==="
git diff --stat -- drivers/iommu/mtk_iommu.c \
                    drivers/mailbox/mtk-cmdq-mailbox.c \
                    drivers/mmc/host/mtk-sd.c \
                    drivers/watchdog/mtk_wdt.c \
                    drivers/pmdomain/mediatek/mtk-pm-domains.c \
                    drivers/pmdomain/mediatek/mt6765-pm-domains.h | sed 's/^/  /'
echo
echo "=== driver-only patch size ==="
ls -l "$OUTDIR/mt6765-driver-only.patch" | sed 's/^/  /'
echo
echo "=== whole-tree diff --stat ==="
git diff --stat | sed 's/^/  /'
