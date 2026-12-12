#!/bin/bash
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1

echo "===== what the concurrent edits actually added ====="
for f in drivers/iommu/mtk_iommu.c drivers/mailbox/mtk-cmdq-mailbox.c \
         drivers/mmc/host/mtk-sd.c drivers/pmdomain/mediatek/mtk-pm-domains.c \
         drivers/watchdog/mtk_wdt.c; do
	echo "--- $f"
	git diff -U0 "$f" | grep -E '^\+' | grep -viE '^\+\+\+' | grep -iE 'compatible|mt6765|mt6761|6765' | head -14
	echo
done

echo "===== new dtsi: which compatibles does it use ====="
grep -nE 'compatible[[:space:]]*=' arch/arm64/boot/dts/mediatek/mt6765.dtsi 2>/dev/null | head -40

echo
echo "===== mt6765.dtsi line count ====="
wc -l arch/arm64/boot/dts/mediatek/mt6765.dtsi 2>/dev/null

echo
echo "===== does HEAD still lack i2c/thermal/scpsys-gce? (re-check HEAD only) ====="
git show HEAD:drivers/i2c/busses/i2c-mt65xx.c | grep -c 'mt6765' || true
git show HEAD:drivers/watchdog/mtk_wdt.c | grep -c 'mt6765' || true
