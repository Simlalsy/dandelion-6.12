#!/bin/bash
# 从 vendor 4.19 DTS 中提取 dandelion 的板级硬件信息（用于 6.12 的 dandelion.dts）
set -u
V=/root/src/dandelion-4.19
D=$V/arch/arm64/boot/dts/mediatek

echo "=== dandelion.dts 规模与 include 关系 ==="
wc -l "$D/dandelion.dts" 2>/dev/null
grep -E '^#include' "$D/dandelion.dts" 2>/dev/null | head -20

echo
echo "=== mt6765.dts 规模与 include ==="
wc -l "$D/mt6765.dts" 2>/dev/null
grep -E '^#include' "$D/mt6765.dts" 2>/dev/null | head -20

echo
echo "=== chosen / stdout-path / memory ==="
grep -A4 -E 'chosen|stdout-path|memory@' "$D/dandelion.dts" "$D/mt6765.dts" 2>/dev/null | head -40

echo
echo "=== dandelion.dts 顶层节点（第一层 &xxx / 节点名） ==="
grep -oE '^\s*(&[a-zA-Z0-9_]+|\s*[a-z0-9_]+@[0-9a-fA-F,]+)\s*\{' "$D/dandelion.dts" 2>/dev/null | tr -d '{' | sed 's/^[[:space:]]*//' | head -60

echo
echo "=== 关键外设线索 ==="
for k in panel lcm nt36672 nvt focaltech ft3 touch goodix emmc ufs sdcard charger mt6357 mt6358 accdet vibrator wlan connsys; do
  n=$(grep -ci "$k" "$D/dandelion.dts" 2>/dev/null || true)
  printf '%-12s dandelion.dts 命中 %s\n' "$k" "${n:-0}"
done

echo
echo "=== dandelion.dts 中 i2c 下的设备（前 40 行）==="
grep -nE '^\s*&i2c[0-9]' "$D/dandelion.dts" 2>/dev/null | head -20

echo
echo "=== vendor 里 mt6765 的 dtsi/头文件清单 ==="
ls -1 "$D" | grep -iE 'mt6765' | head -30

echo
echo "=== 触摸/面板相关 dtsi ==="
ls -1 "$D" | grep -iE 'touch|lcm|panel' | head -20
