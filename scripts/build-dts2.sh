#!/bin/bash
# 用 rabbit 的 mt6765.dtsi 编译一个参考板 dts，验证 6.12 的 dt-bindings 是否够用
set -u
W=/root/src/dts-work2
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
A=/root/src/ack-6.12
rm -rf "$W"; mkdir -p "$W"

cp "$R/arch/arm64/boot/dts/mediatek/mt6765.dtsi" "$W/"
cp "$R/arch/arm64/boot/dts/mediatek/mt6357.dtsi" "$W/"
cp "$R/arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dts" "$W/"

# 把 rabbit 里缺的 dt-bindings 头补齐（6.12 缺的那些）
for h in \
  include/dt-bindings/clock/mt6765-clk.h \
  include/dt-bindings/gce/mediatek,mt6765-gce.h \
  include/dt-bindings/memory/mt6765-larb-port.h \
  include/dt-bindings/pinctrl/mediatek,mt6765-pinfunc.h \
  include/dt-bindings/power/mediatek,mt6765-power.h \
  include/dt-bindings/reset/mediatek,mt6765-resets.h \
  include/dt-bindings/iio/adc/mediatek,mt6357-auxadc.h ; do
  # rabbit 的头是 7.3.8 的超集（多出 PMIC_AP 等时钟 ID），必须覆盖 6.12 的旧版
  if [ -e "$R/$h" ]; then
    mkdir -p "$W/$(dirname "$h")"
    cp "$R/$h" "$W/$h"
    echo "补头(覆盖): $h"
  fi
done

# mt6765-pinfunc.h 会 include "mt65xx.h"（同目录），从 rabbit 树或 anvil 取材里补
for cand in "$R/include/dt-bindings/pinctrl/mt65xx.h" /mnt/e/dandelion-6.12/refs/anvil/mt65xx.h; do
  if [ -e "$cand" ]; then
    mkdir -p "$W/include/dt-bindings/pinctrl"
    cp "$cand" "$W/include/dt-bindings/pinctrl/mt65xx.h"
    echo "补头: mt65xx.h (来自 $cand)"
    break
  fi
done

cd "$W" || exit 1cpp -nostdinc -I "$W/include" -I "$A/include" -I "$A/arch/arm64/boot/dts" -I "$W" \
    -undef -D__DTS__ -x assembler-with-cpp -o /tmp/roo.dts.pre mt6765-nokia-roo.dts 2>/tmp/cpp2.err
echo "cpp rc=$?  错误: $(grep -c error /tmp/cpp2.err 2>/dev/null || echo 0)"
grep -E 'fatal error|error:' /tmp/cpp2.err | head -10
if [ -s /tmp/roo.dts.pre ]; then
  dtc -I dts -O dtb -o "$W/roo.dtb" /tmp/roo.dts.pre 2>/tmp/dtc2.err
  echo "dtc rc=$?"
  head -15 /tmp/dtc2.err
  ls -lh "$W/roo.dtb" 2>/dev/null
fi
