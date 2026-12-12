#!/bin/bash
# 检查 rabbit 的 mt6765.dtsi 里起机必需节点（memory/mmc0/mmc1 等）的状态
set -u
F=/mnt/e/dandelion-6.12/refs/rabbit-r1-extract/dts/mt6765.dtsi

echo "=== memory 节点 ==="
grep -n -A6 -E '^\s+memory' "$F" || echo "(dtsi 无 memory 节点，由板级提供)"

echo
echo "=== 顶层节点清单（一级）==="
grep -nE '^\t[a-z0-9_]+: [a-z0-9_,@.-]+ \{' "$F" | head -60

echo
echo "=== mmc 节点 ==="
grep -n -A16 -E 'mmc0: mmc@|mmc1: mmc@' "$F" | head -45

echo
echo "=== uart 节点 ==="
grep -n -A10 -E 'uart0: |uart1: ' "$F" | head -30

echo
echo "=== pwrap / mt6357 ==="
grep -n -A12 'pwrap: ' "$F" | head -25

echo
echo "=== scpsys ==="
grep -n -A14 'scpsys: ' "$F" | head -20

echo
echo "=== 各节点 status 统计 ==="
grep -c 'status = "disabled"' "$F"
echo "disabled 节点:"
grep -B12 'status = "disabled"' "$F" | grep -E '^\t[a-z0-9_]+:' | head -30
