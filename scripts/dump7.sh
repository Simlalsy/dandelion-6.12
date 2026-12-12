#!/bin/bash
# Round 7: dvfsrc/emi (deeper path), thermal node, smi, consys, spmi.
set -u
K=/root/src/ack-6.12
D=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
cd "$K" || exit 1

echo "======== dvfsrc / emi real paths ========"
find drivers -name 'mtk-dvfsrc*' -o -name 'mtk-emi*' -o -name '*dvfsrc*' | head
echo "--- dvfsrc of_match:"
grep -rnE '\.compatible[[:space:]]*=' drivers/memory/mediatek/mtk-dvfsrc.c 2>/dev/null | head
echo "--- emi of_match:"
grep -rnE '\.compatible[[:space:]]*=' drivers/memory/mediatek/mtk-emi.c 2>/dev/null | head
echo "--- regulator/mtk-dvfsrc-regulator.c of_match:"
grep -nE '\.compatible[[:space:]]*=' drivers/regulator/mtk-dvfsrc-regulator.c 2>/dev/null | head

echo
echo "======== dts: thermal ========"
grep -n -iE 'thermal' "$D" | head -20

echo
echo "======== dts: smi nodes ========"
grep -nE 'compatible[[:space:]]*=.*smi' "$D" | head -12

echo
echo "======== dts: consys + spmi + mipi_tx + hdmi ========"
grep -nE 'compatible[[:space:]]*=.*(consys|spmi|mipi_tx|hdmi|dsi)' "$D" | head -12

echo
echo "======== dts: gce / cmdq ========"
sed -n '2590,2620p' "$D"
