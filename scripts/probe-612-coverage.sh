#!/bin/bash
# 盘点 ACK 6.12 对 MT6765/MT6762 的支持覆盖：哪些驱动已经有 compatible，哪些还没有
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== 全树 mt6765/mt6762 命中的驱动文件（排除 bindings 与 dts） ==="
grep -rl --include='*.c' --include='*.h' -iE 'mt6765|mt6762' drivers/ arch/arm64/ 2>/dev/null \
  | grep -vE 'bindings|boot/dts' | sort | head -60

echo
echo "=== 各类驱动是否支持（按 compatible 字符串判断） ==="
check() {
  local name="$1"; shift
  local hit=""
  for pat in "$@"; do
    if grep -rqiE "$pat" drivers/ 2>/dev/null; then hit="$hit $pat"; fi
  done
  if [ -n "$hit" ]; then printf '%-24s 支持:%s\n' "$name" "$hit"
  else printf '%-24s —— 未找到\n' "$name"; fi
}
check "pinctrl"        'mediatek,mt6765-pinctrl'
check "clock topckgen" 'mediatek,mt6765-topckgen'
check "clock infracfg" 'mediatek,mt6765-infracfg'
check "clock pericfg"  'mediatek,mt6765-pericfg'
check "clock apmixedsys" 'mediatek,mt6765-apmixedsys'
check "clock mmsys"    'mediatek,mt6765-mmsys'
check "clock imgsys"   'mediatek,mt6765-imgsys'
check "clock vcodecsys" 'mediatek,mt6765-vcodecsys'
check "clock audsys"   'mediatek,mt6765-audsys'
check "pwrap"          'mediatek,mt6765-pwrap'
check "scpsys"         'mediatek,mt6765-scpsys'
check "mmc (mtk-sd)"   'mediatek,mt6765-mmc'
check "usb (mtu3)"     'mediatek,mt6765-mtu3'
check "usb phy (tphy)" 'mediatek,mt6765-tphy'
check "iommu"          'mediatek,mt6765-iommu'
check "thermal"        'mediatek,mt6765-thermal'
check "watchdog"       'mediatek,mt6765-wdt'
check "uart (8250_mtk)" 'mediatek,mt6765-uart'
check "i2c"            'mediatek,mt6765-i2c'
check "spi"            'mediatek,mt6765-spi'
check "keypad"         'mediatek,mt6765-keypad'
check "efuse/nvmem"    'mediatek,mt6765-efuse'
check "gce (cmdq)"     'mediatek,mt6765-gce'
check "display (drm)"  'mediatek,mt6765-mmsys'
check "scp"            'mediatek,mt6765-scp'
check "disp pwm"       'mediatek,mt6765-disp-pwm'
check "mt6357 pmic"    'mediatek,mt6357'
check "mt6357 regulator" 'mt6357-regulator'
check "rtc (mt6397)"   'mt6397-rtc'

echo
echo "=== mt6357/mt6397 相关文件 ==="
find drivers -iname '*6357*' -o -iname '*6397*' 2>/dev/null | head -20

echo
echo "=== drm/mediatek 支持的 SoC compatible 列表 ==="
grep -rhoE '"mediatek,mt[0-9]+-mmsys"' drivers/gpu/drm/mediatek/ 2>/dev/null | sort -u

echo
echo "=== dts 目录里是否有 mt6765 ==="
ls arch/arm64/boot/dts/mediatek/ | grep -iE '6765|6762|8365' || echo '(无)'

echo
echo "=== 关键驱动对 mt6765 的引用（逐文件计数） ==="
for f in drivers/mmc/host/mtk-sd.c drivers/iommu/mtk_iommu.c drivers/soc/mediatek/mtk-scpsys.c \
         drivers/thermal/mediatek/*.c drivers/usb/mtu3/*.c drivers/phy/mediatek/phy-mtk-tphy.c \
         drivers/soc/mediatek/mtk-pmic-wrap.c drivers/clk/mediatek/clk-mt6765.c; do
  [ -e "$f" ] || continue
  n=$(grep -ci -E 'mt6765|mt6762' "$f")
  printf '%-52s %s 处\n' "$f" "$n"
done
