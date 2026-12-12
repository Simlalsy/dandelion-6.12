#!/bin/bash
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1
p() { echo "### $1"; grep -nE '\.compatible[[:space:]]*=|IRQCHIP_DECLARE|CLK_OF_DECLARE' "$1" 2>/dev/null | head -12; echo; }

echo "== mmsys clock vs display conflict =="
grep -n 'mt6765-mmsys\|of_match' drivers/clk/mediatek/clk-mt6765-mm.c | head -8

echo
p drivers/pwm/pwm-mediatek.c
p drivers/remoteproc/mtk_scp.c
p drivers/gpu/drm/mediatek/mtk_dsi.c
p drivers/gpu/drm/mediatek/mtk_dpi.c
p drivers/rtc/rtc-mt6397.c
p drivers/soc/mediatek/mtk-devapc.c
p drivers/watchdog/mtk_wdt.c

echo "== Kconfig: MTK_WDT symbol =="
grep -rn 'config MTK_WDT' drivers/watchdog/Kconfig
echo "== Kconfig: pmdomains symbol =="
grep -rn 'MTK_SCPSYS_PM_DOMAINS' drivers/pmdomain/mediatek/Kconfig | head -3
echo "== compat check: dcm / fhctl / mcdi / cci =="
grep -rn 'dcm\|fhctl\|mcdi' --include=*.c drivers/clk/mediatek/ | head -5
echo "== mtk_scp compatibles =="
grep -n 'mediatek,mt' drivers/remoteproc/mtk_scp.c | head -12
