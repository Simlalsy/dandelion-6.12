#!/bin/bash
# 把 MT6765 的 dts/头文件注入 ACK 6.12 树，用内核自己的构建系统编 dtb
# 这样 dtc 的 include 路径、预处理器宏都由 kbuild 保证，不会出现自制 cpp 的头文件错乱
set -u
A=/root/src/ack-6.12
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
D="$A/arch/arm64/boot/dts/mediatek"
B="$A/include/dt-bindings"

cd "$A" || exit 1

echo "=== git 状态（确认不是脏树）==="
git status --porcelain | head -5
echo "(以上为空表示干净)"

echo
echo "=== 1) 补 dt-bindings（6.12 缺的）==="
mkdir -p "$B/gce" "$B/memory" "$B/reset"
declare -a MAP=(
  "include/dt-bindings/pinctrl/mediatek,mt6765-pinfunc.h|$B/pinctrl/mediatek,mt6765-pinfunc.h"
  "include/dt-bindings/pinctrl/mt65xx.h|$B/pinctrl/mt65xx.h"
  "include/dt-bindings/memory/mt6765-larb-port.h|$B/memory/mt6765-larb-port.h"
  "include/dt-bindings/gce/mediatek,mt6765-gce.h|$B/gce/mediatek,mt6765-gce.h"
  "include/dt-bindings/reset/mediatek,mt6765-resets.h|$B/reset/mediatek,mt6765-resets.h"
  "include/dt-bindings/iio/adc/mediatek,mt6357-auxadc.h|$B/iio/adc/mediatek,mt6357-auxadc.h"
)
for m in "${MAP[@]}"; do
  src="${m%%|*}"; dst="${m##*|}"
  if [ -e "$R/$src" ]; then
    mkdir -p "$(dirname "$dst")"
    cp "$R/$src" "$dst"
    echo "  + $(basename "$dst")"
  else
    echo "  - 源缺失: $src"
  fi
done

echo
echo "=== 2) 拷贝 dts/dtsi ==="
for f in mt6765.dtsi mt6357.dtsi mt6765-nokia-roo.dts; do
  if [ -e "$R/arch/arm64/boot/dts/mediatek/$f" ]; then
    cp "$R/arch/arm64/boot/dts/mediatek/$f" "$D/"
    echo "  + $f"
  fi
done

echo
echo "=== 3) Makefile 增加条目 ==="
if ! grep -q 'mt6765-nokia-roo.dtb' "$D/Makefile"; then
  echo 'dtb-$(CONFIG_ARCH_MEDIATEK) += mt6765-nokia-roo.dtb' >> "$D/Makefile"
  echo "  + Makefile 条目"
else
  echo "  = 已存在"
fi

echo
echo "=== 4) 编译 dtb ==="
make ARCH=arm64 LLVM=1 mt6765-nokia-roo.dtb 2>&1 | tail -40
echo "rc=$?"
ls -lh "$D/mt6765-nokia-roo.dtb" 2>/dev/null || echo "(未生成)"
