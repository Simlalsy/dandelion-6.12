#!/bin/bash
set -u
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
A=/root/src/ack-6.12

echo "=== rabbit 的 mtk-pm-domains.c 里 mt6765 相关行 ==="
grep -n 'mt6765' "$R/drivers/pmdomain/mediatek/mtk-pm-domains.c" | head -10
echo "--- 与 6.12 的差异行数 ---"
diff -u "$A/drivers/pmdomain/mediatek/mtk-pm-domains.c" "$R/drivers/pmdomain/mediatek/mtk-pm-domains.c" 2>/dev/null | grep -cE '^[+-][^+-]'

echo
echo "=== rabbit 的 mtk-pm-domains.c 里 mt6765 块（上下文 15 行）==="
grep -n -B14 -A6 'mt6765-power-controller' "$R/drivers/pmdomain/mediatek/mtk-pm-domains.c" | head -40

echo
echo "=== rabbit 的 cmdq-mailbox 里 mt6765 ==="
grep -n 'mt6765' "$R/drivers/mailbox/mtk-cmdq-mailbox.c" | head -10

echo
echo "=== rabbit 的 iommu 里 mt6765 ==="
grep -n 'mt6765' "$R/drivers/iommu/mtk_iommu.c" "$R/drivers/iommu/mtk_iommu_v1.c" 2>/dev/null | head -10

echo
echo "=== rabbit 的 mtk-sd.c 里 mt6765 ==="
grep -n 'mt6765' "$R/drivers/mmc/host/mtk-sd.c" | head -10

echo
echo "=== rabbit 的 mtk_wdt.c 里 mt6765 ==="
grep -n 'mt6765' "$R/drivers/watchdog/mtk_wdt.c" | head -10
