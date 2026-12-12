#!/bin/bash
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1
echo "=== watchdog Kconfig 里 mediatek 的 config 名 ==="
grep -n -B12 'module will be called mtk_wdt' drivers/watchdog/Kconfig | grep -E '^[0-9]+-config|^[0-9]+-	tristate' | head
echo
echo "=== .config 里 MEDIATEK/watchdog 相关 ==="
grep -E 'MTK_SCPSYS|MTK_WDT|MEDIATEK_WATCHDOG|MTK_CMDQ|MTK_IOMMU|PINCTRL_MT6765|COMMON_CLK_MT6765' .config
echo
echo "=== Makefile 里 watchdog 的对象 ==="
grep -n 'mtk_wdt' drivers/watchdog/Makefile
