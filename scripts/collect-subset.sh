#!/bin/bash
# 从 rabbit 7.3.8 树里抽取「G1 起机所需的最小文件集」，并与 6.12 对比
set -u
R=/mnt/e/dandelion-6.12/refs/rabbit-r1
A=/root/src/ack-6.12
C=/root/src/subset
rm -rf "$C"; mkdir -p "$C"

copy() {
  local rel="$1"
  if [ -e "$R/$rel" ]; then
    mkdir -p "$C/$(dirname "$rel")"
    cp -a "$R/$rel" "$C/$rel"
    return 0
  fi
  return 1
}

echo "=== 复制 dts / bindings ==="
for f in \
  arch/arm64/boot/dts/mediatek/mt6765.dtsi \
  arch/arm64/boot/dts/mediatek/mt6765-rabbit-r1.dts \
  arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dts \
  arch/arm64/boot/dts/mediatek/mt6357.dtsi \
  include/dt-bindings/clock/mt6765-clk.h \
  include/dt-bindings/gce/mediatek,mt6765-gce.h \
  include/dt-bindings/memory/mt6765-larb-port.h \
  include/dt-bindings/pinctrl/mediatek,mt6765-pinfunc.h \
  include/dt-bindings/power/mediatek,mt6765-power.h \
  include/dt-bindings/reset/mediatek,mt6765-resets.h \
  include/dt-bindings/iio/adc/mediatek,mt6357-auxadc.h ; do
  copy "$f" && echo "  + $f" || echo "  - 缺 $f"
done

echo
echo "=== 复制平台驱动 ==="
for pat in 'drivers/soc/mediatek/mt6765*' 'drivers/soc/mediatek/mtk-scpsys*' 'drivers/soc/mediatek/mtk-mcdi*' \
           'drivers/soc/mediatek/mtk-spm*' 'drivers/clk/mediatek/*6765*' 'drivers/pinctrl/mediatek/*6765*' \
           'drivers/iommu/mtk_iommu*' 'drivers/mailbox/*' 'drivers/thermal/mediatek/*' \
           'drivers/watchdog/mtk_wdt*' 'drivers/mmc/host/mtk-sd*' 'drivers/i2c/busses/i2c-mt65xx*' \
           'drivers/tty/serial/8250/8250_mtk*' 'drivers/regulator/mt6357*' 'drivers/mfd/mt6397*' \
           'drivers/rtc/rtc-mt6397*' 'drivers/power/supply/mediatek/*' 'drivers/nvmem/mtk-efuse*' \
           'drivers/soc/mediatek/*spmi*'; do
  for f in $R/$pat; do
    [ -e "$f" ] || continue
    rel=${f#$R/}
    copy "$rel" >/dev/null && echo "  + $rel"
  done
done

echo
echo "=== 文件集规模 ==="
du -sh "$C" 2>/dev/null
find "$C" -type f | wc -l

echo
echo "=== 与 6.12 的差异（仅统计，逐文件）==="
printf '%-64s %-8s %s\n' '文件' '6.12' '差异行数'
while IFS= read -r f; do
  rel=${f#$C/}
  if [ -e "$A/$rel" ]; then
    n=$(diff -u "$A/$rel" "$f" 2>/dev/null | grep -cE '^[+-][^+-]')
    printf '%-64s %-8s %s\n' "$rel" '有' "$n"
  else
    printf '%-64s %-8s %s\n' "$rel" '缺' '新增文件'
  fi
done < <(find "$C" -type f | sort) | head -60
