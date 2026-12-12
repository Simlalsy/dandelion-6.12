#!/bin/bash
# 同步 rabbit(7.3.8) 的 MT6765 dt-bindings 与 dts 到 ACK 6.12 树，然后编 dtb
# 注意：只复制真实文件，跳过 Windows checkout 产生的"符号链接文本"
set -u
A=/root/src/ack-6.12
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
D="$A/arch/arm64/boot/dts/mediatek"
B="$A/include/dt-bindings"

# 判据：小于 200 字节且首行不含 SPDX 的，视为被摊平的 symlink，跳过
is_real_header() {
  local f="$1"
  [ -f "$f" ] || return 1
  local sz
  sz=$(stat -c %s "$f" 2>/dev/null || echo 0)
  if [ "$sz" -lt 200 ]; then
    head -1 "$f" | grep -q 'SPDX' || return 1
  fi
  return 0
}

echo "=== 1) dt-bindings ==="
while IFS='|' read -r src dst; do
  [ -z "$src" ] && continue
  if is_real_header "$R/$src"; then
    mkdir -p "$(dirname "$B/$dst")"
    cp "$R/$src" "$B/$dst"
    printf '  + %-44s (%s B)\n' "$dst" "$(stat -c %s "$B/$dst")"
  else
    printf '  - 跳过(非真实文件): %s\n' "$src"
  fi
done <<'EOF'
include/dt-bindings/pinctrl/mediatek,mt6765-pinfunc.h|pinctrl/mediatek,mt6765-pinfunc.h
include/dt-bindings/pinctrl/mt65xx.h|pinctrl/mt65xx.h
include/dt-bindings/memory/mt6765-larb-port.h|memory/mt6765-larb-port.h
include/dt-bindings/gce/mediatek,mt6765-gce.h|gce/mediatek,mt6765-gce.h
include/dt-bindings/reset/mediatek,mt6765-resets.h|reset/mediatek,mt6765-resets.h
include/dt-bindings/iio/adc/mediatek,mt6357-auxadc.h|iio/adc/mediatek,mt6357-auxadc.h
include/dt-bindings/power/mediatek,mt6765-power.h|power/mediatek,mt6765-power.h
include/dt-bindings/clock/mt6765-clk.h|clock/mt6765-clk.h
EOF

echo
echo "=== 2) dts/dtsi ==="
for f in mt6765.dtsi mt6357.dtsi mt6765-nokia-roo.dts; do
  if [ -f "$R/arch/arm64/boot/dts/mediatek/$f" ]; then
    cp "$R/arch/arm64/boot/dts/mediatek/$f" "$D/"
    printf '  + %s (%s B)\n' "$f" "$(stat -c %s "$D/$f")"
  fi
done

echo
echo "=== 3) Makefile ==="
if ! grep -q 'mt6765-nokia-roo.dtb' "$D/Makefile"; then
  echo 'dtb-$(CONFIG_ARCH_MEDIATEK) += mt6765-nokia-roo.dtb' >> "$D/Makefile"
  echo "  + 已追加"
else
  echo "  = 已存在"
fi

echo
echo "=== 4) 编译 dtb ==="
cd "$A" || exit 1
make ARCH=arm64 LLVM=1 mediatek/mt6765-nokia-roo.dtb 2>&1 | tail -25
echo "--- 产物 ---"
ls -lh "$D/mt6765-nokia-roo.dtb" 2>/dev/null || echo "(未生成)"
