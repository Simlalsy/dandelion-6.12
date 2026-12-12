#!/bin/bash
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== watchdog 的 Kconfig 符号 ==="
grep -rn -B2 -A6 'mtk_wdt' drivers/watchdog/Kconfig | head -20
echo
echo "=== pmdomain Kconfig ==="
grep -n -A8 'config MTK_SCPSYS' drivers/pmdomain/mediatek/Kconfig | head -20
echo
echo "=== mtk-scpsys 是否还参与编译 ==="
grep -n 'mtk-scpsys' drivers/pmdomain/mediatek/Makefile
grep -n 'pm-domains' drivers/pmdomain/mediatek/Makefile
