#!/bin/bash
# 检查 anvil mt6765.dts 里起机必需节点的形态
F=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
echo "=== memory / bootargs / chosen ==="
grep -n -A6 -E 'memory|bootargs|stdout-path' "$F" | head -60
echo
echo "=== uart 节点 ==="
grep -n -B2 -A18 -E 'serial@1100[0-9a-f]+' "$F" | head -70
echo
echo "=== mmc0 ==="
grep -n -B2 -A22 -E 'mmc@11230000|mmc0:' "$F" | head -60
echo
echo "=== pwrap / pmic ==="
grep -n -B2 -A14 -E 'pwrap@|mt6357' "$F" | head -60
