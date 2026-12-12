#!/bin/bash
# 从真机 boot.img 的 dtb（反编译所得）里抽取起机关键节点的真实值
set -u
F=/root/src/stock-decompiled.dts

echo "=== 文件 ==="
wc -l "$F"

echo
echo "=== memory + reserved-memory 中的 ramoops ==="
grep -n -A4 -E 'ramoops|pstore|log_store' "$F" | head -30

echo
echo "=== mmc0 / mmc1 ==="
grep -n -A22 -E 'mmc0: mmc@11230000|mmc@11230000 \{' "$F" | head -30

echo
echo "=== msdc 相关 pinctrl ==="
grep -n -E 'msdc0|msdc1' "$F" | head -20

echo
echo "=== uart0 ==="
grep -n -A12 'serial@11002000' "$F" | head -18

echo
echo "=== pwrap ==="
grep -n -A10 'pwrap@1000d000' "$F" | head -16

echo
echo "=== scpsys ==="
grep -n -A6 '10006000' "$F" | head -12

echo
echo "=== 顶层节点（一级，带 @ 地址）==="
grep -oE '^\t[a-z0-9_,-]+@[0-9a-fA-F]+ \{' "$F" | tr -d '\t{' | head -70
