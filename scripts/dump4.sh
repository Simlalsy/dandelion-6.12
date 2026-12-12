#!/bin/bash
# Round 4: timer nodes in the dts, dvfsrc/emi drivers, and a few loose ends.
set -u
K=/root/src/ack-6.12
D=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
cd "$K" || exit 1

echo "======== dts: timer-related nodes ========"
grep -n -i 'timer' "$D" | head -30
echo
echo "======== dts: line 1780-1820 (sys_timer) ========"
sed -n '1780,1820p' "$D"
echo
echo "======== dts: uart nodes (3020-3060) ========"
sed -n '3020,3060p' "$D"

echo
echo "======== 8250_mtk: how match data is used ========"
grep -n 'of_device_get_match_data\|mtk8250_of_match\|MODULE_DEVICE_TABLE' drivers/tty/serial/8250/8250_mtk.c | head -20

echo
echo "======== dvfsrc / emi / sram drivers ========"
ls drivers/soc/mediatek/ | grep -iE 'dvfs|emi|sram|mtk-'
echo "--- dvfsrc compatibles:"
grep -nE '\.compatible[[:space:]]*=' drivers/soc/mediatek/mtk-dvfsrc.c 2>/dev/null | head
echo "--- emi:"
grep -rnE '\.compatible[[:space:]]*=' drivers/memory/mediatek/*.c 2>/dev/null | grep -i emi | head

echo
echo "======== consys / connectivity ========"
ls drivers/soc/mediatek/ | head -40
grep -rn 'consys' --include=*.c drivers/ 2>/dev/null | head -5

echo
echo "======== mt6357 fuel gauge / charger ========"
grep -rn 'mt6357' --include=*.c --include=Kconfig drivers/power/supply/ drivers/mfd/ 2>/dev/null | head -10
ls drivers/power/supply/ | grep -iE 'mtk|mt6' | head
