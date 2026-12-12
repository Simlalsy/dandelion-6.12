#!/bin/bash
# 探查 vendor 侧最小子系统的结构与依赖（sync / m4u / ion）
set -u
V=/root/src/dandelion-4.19
for d in drivers/misc/mediatek/sync drivers/misc/mediatek/m4u; do
  echo "================ $d ================"
  echo "--- 文件 ---"
  find "$V/$d" -maxdepth 2 -type f | sed "s#$V/##" | head -25
  echo "--- 文件数/行数 ---"
  printf '文件 %s / 行数 %s\n' "$(find "$V/$d" -type f | wc -l)" "$(find "$V/$d" \( -name '*.c' -o -name '*.h' \) -print0 | xargs -0 cat 2>/dev/null | wc -l)"
  echo "--- Kconfig ---"
  sed -n '1,30p' "$V/$d/Kconfig" 2>/dev/null
  echo "--- Makefile ---"
  sed -n '1,30p' "$V/$d/Makefile" 2>/dev/null
  echo "--- 头文件依赖（前 20 个不同项）---"
  grep -rhoE '^#include *[<"][^>"]+[>"]' "$V/$d" 2>/dev/null | sed -E 's/#include *[<"]//; s/[>"]$//' | sort | uniq -c | sort -rn | head -20
done

echo
echo "================ ION（Android + MTK） ================"
ls -1 "$V/drivers/staging/android/ion" | head -20
echo "--- mtk ion 目录 ---"
ls -d "$V/drivers/misc/mediatek"/ion* 2>/dev/null || echo "(无 drivers/misc/mediatek/ion)"

echo
echo "================ vendor include 结构 ================"
ls -1 "$V/drivers/misc/mediatek/include" | head -30
printf 'include 下文件数: %s\n' "$(find "$V/drivers/misc/mediatek/include" -type f | wc -l)"

echo
echo "================ 6.12 侧现有 mainline MTK 驱动 ================"
A=/root/src/ack-6.12
for p in drivers/clk/mediatek drivers/pinctrl/mediatek drivers/mmc/host/mtk-sd.c drivers/iommu/mtk_iommu.c \
         drivers/iommu/mtk_iommu_v1.c drivers/soc/mediatek drivers/usb/mtu3 drivers/phy/mediatek \
         drivers/thermal/mediatek drivers/mfd/mt6397 drivers/regulator/mt6358-regulator.c \
         drivers/gpu/drm/mediatek drivers/watchdog/mtk_wdt.c drivers/spi/spi-mt65xx.c; do
  if [ -e "$A/$p" ]; then printf '%-46s 存在\n' "$p"; else printf '%-46s -\n' "$p"; fi
done
echo
echo "--- 6.12 里 mt6765 相关文件 ---"
find "$A/arch/arm64/boot/dts/mediatek" "$A/drivers" -name '*6765*' -o -name '*6762*' 2>/dev/null | sed "s#$A/##" | head -30
