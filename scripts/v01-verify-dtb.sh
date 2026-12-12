#!/bin/bash
# 反编译 dandelion.dtb，逐项确认 memory / uart / mmc / pwrap / ramoops
set -e
K=/root/src/ack-6.12
DTB=$K/arch/arm64/boot/dts/mediatek/dandelion.dtb
OUT=/tmp/dandelion.dts

echo "=== dtc 版本 ==="
dtc --version 2>/dev/null || $K/scripts/dtc/dtc --version

echo
echo "=== 反编译 ==="
if command -v dtc >/dev/null 2>&1; then DTC=dtc; else DTC=$K/scripts/dtc/dtc; fi
$DTC -I dtb -O dts -o $OUT $DTB 2>&1 | head -5
wc -l $OUT

echo
echo "=== 1. memory ==="
grep -n -A4 'memory@40000000' $OUT

echo
echo "=== 2. chosen ==="
grep -n -A4 'chosen {' $OUT

echo
echo "=== 3. ramoops ==="
grep -n -A9 'ramoops@b0000000' $OUT

echo
echo "=== 4. uart0 ==="
grep -n -A10 'serial@11002000' $OUT

echo
echo "=== 5. mmc0 ==="
grep -n -A22 'mmc@11230000' $OUT

echo
echo "=== 6. pwrap ==="
grep -n -A14 'pwrap@1000d000' $OUT

echo
echo "=== 7. mt6357 pmic 子节点是否在 ==="
grep -n 'mt6357\|buck-vproc\|ldo-vemc\|ldo-vio18' $OUT | head -12

echo
echo "=== 8. mmc0 pinmux 组 ==="
grep -n -A6 'mmc0-pins-default\|mmc0-pins-uhs' $OUT | head -40
