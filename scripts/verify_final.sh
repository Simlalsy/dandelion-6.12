#!/bin/bash
# Final verification: confirm HEAD-state for the G1 set + a few loose bindings.
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1

echo "== HEAD state of modified drivers (mt6779 entries that G1 relies on) =="
for f in drivers/mmc/host/mtk-sd.c drivers/iommu/mtk_iommu.c drivers/mailbox/mtk-cmdq-mailbox.c; do
	echo "--- $f (HEAD)"
	git show HEAD:$f | grep -nE 'mt6779|mt6761|mt6765' | head -6
done

echo
echo "== HEAD: pm-domains / wdt have no mt6765 =="
git show HEAD:drivers/pmdomain/mediatek/mtk-pm-domains.c | grep -c mt6765
git show HEAD:drivers/watchdog/mtk_wdt.c | grep -c mt6765

echo
echo "== loose bindings: presence anywhere in drivers/ =="
for s in 'arm,sec-rng' 'regulator-vibrator' 'mediatek,mt6577-uart-dma' 'mediatek,devinfo' \
         'mediatek,efuse' 'mediatek,kp' 'mediatek,trng' 'mediatek,scp' 'mediatek,sspm' \
         'mediatek,masp' 'mediatek,devapc' 'mediatek,sleep' 'mediatek,pericfg' \
         'mediatek,mt6765-mmsys' 'mediatek,mtkfb' 'mediatek,mt6765-consys' 'mediatek,wifi' \
         'goodix,touch' 'mediatek,goodix-fp'; do
	n=$(grep -rlF "$s" --include=*.c --include=*.h drivers/ sound/ 2>/dev/null | head -3 | tr '\n' ' ')
	printf '%-30s %s\n' "$s" "${n:-<none>}"
done

echo
echo "== mt6765-rng / mtk_rng =="
grep -rn 'mt6765-rng\|mediatek,.*rng' --include=*.c drivers/char/hw_random/ | head -5
