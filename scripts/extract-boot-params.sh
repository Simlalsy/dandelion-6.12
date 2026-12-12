#!/bin/bash
# 从 vendor 4.19 树提取 dandelion 的起机关键参数
set -u
V=/root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek

echo "=== vendor mt6765.dts: memory 节点 ==="
grep -n -A8 -E '^\s*memory@|memory \{' "$V/mt6765.dts" | head -30

echo
echo "=== vendor: 保留内存中 ramoops/console 相关 ==="
grep -n -E 'ramoops|pstore|log_store|console' "$V/mt6765.dts" | head -10

echo
echo "=== vendor: mmc0 节点 ==="
grep -n -A24 -E 'mmc0: mmc@11230000|mmc@11230000' "$V/mt6765.dts" | head -35

echo
echo "=== vendor: uart0 ==="
grep -n -A12 -E 'serial@11002000' "$V/mt6765.dts" | head -20

echo
echo "=== vendor: bootargs 原文 ==="
grep -n -A12 'bootargs = ' "$V/mt6765.dts" | head -20

echo
echo "=== dandelion/cust.dtsi 是否有内容 ==="
ls -l "$V/dandelion/" 2>/dev/null | head
wc -l "$V/dandelion/cust.dtsi" 2>/dev/null
