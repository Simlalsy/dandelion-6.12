#!/bin/bash
# 排查 VA_BITS=52 的来源，并对比 GKI / vendor 的设置
set -u
A=/root/src/ack-6.12
V=/root/src/dandelion-4.19

echo "=== 1) 我们 .config 里的 VA/PA 设置 ==="
grep -E 'ARM64_VA_BITS|ARM64_PA_BITS|ARM64_4K_PAGES|ARM64_64K_PAGES|ARM64_16K_PAGES|ARM64_LVA' "$A/.config" || echo "(无)"

echo
echo "=== 2) arm64 defconfig 里原本写的是什么 ==="
grep -nE 'VA_BITS|PA_BITS' "$A/arch/arm64/configs/defconfig" || echo "(defconfig 未显式指定 → 走 Kconfig 默认)"

echo
echo "=== 3) Kconfig 里 VA_BITS 的默认值 ==="
grep -n -A4 -E '^config ARM64_VA_BITS$|^config ARM64_VA_BITS_39|^config ARM64_VA_BITS_48|^config ARM64_VA_BITS_52|^choice' "$A/arch/arm64/Kconfig" | grep -A4 -E 'VA_BITS|choice' | head -40

echo
echo "=== 4) GKI defconfig 的 VA_BITS ==="
grep -nE 'VA_BITS|PA_BITS' "$A/arch/arm64/configs/gki_defconfig" 2>/dev/null || echo "(无 gki_defconfig)"
ls "$A/arch/arm64/configs/" | grep -i gki

echo
echo "=== 5) 原厂 4.19 vendor 的 VA_BITS ==="
grep -E 'CONFIG_ARM64_VA_BITS|CONFIG_ARM64_PA_BITS' "$V/arch/arm64/configs/dandelion_defconfig" 2>/dev/null || echo "(defconfig 未写)"
grep -rn 'ARM64_VA_BITS' "$V/arch/arm64/Kconfig" 2>/dev/null | head -5

echo
echo "=== 6) 从原厂 kernel 二进制里找 VA_BITS 线索（A53 只支持到 40 位 PA / 48 位 VA）==="
echo "CPU: Cortex-A53 (ARMv8.0-A)，不支持 LVA(52-bit VA)"
