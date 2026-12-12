#!/bin/bash
# Round 6: remaining specifics.
set -u
K=/root/src/ack-6.12
D=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
cd "$K" || exit 1

echo "======== where is dvfsrc / emi ========"
find drivers -maxdepth 3 -name '*dvfsrc*' -o -maxdepth 3 -name '*emi*' | head -20
echo "--- dvfsrc of_match:"
grep -rnE '\.compatible[[:space:]]*=' $(find drivers -name 'mtk-dvfsrc.c') 2>/dev/null | head
echo "--- emi of_match:"
grep -rnE '\.compatible[[:space:]]*=' $(find drivers -name 'mtk-emi.c') 2>/dev/null | head

echo
echo "======== WDT + pmdomain Kconfig symbols ========"
grep -nE 'config .*WDT' drivers/watchdog/Kconfig | grep -i mtk
grep -nE 'config ' drivers/pmdomain/mediatek/Kconfig

echo
echo "======== dts: thermal / efuse / spmi / dvfsrc / consys nodes ========"
grep -n -A3 -E '^\s*(thermal|therm|efuse|spmi|dvfsrc|consys|smi_common|smi_larb)' "$D" | grep -E 'compatible|^[0-9]+[:|-]' | head -40
echo "---- raw grep for thermal/efuse by node:"
grep -nE 'compatible[[:space:]]*=.*(thermal|efuse|spmi|dvfsrc|consys)' "$D" | head -20

echo
echo "======== dts: mmc / msdc nodes ========"
grep -n -B1 -A6 'mt6779-mmc' "$D" | head -30

echo
echo "======== emi/emi_ctrl node? ========"
grep -n 'emi' "$D" | head -10
