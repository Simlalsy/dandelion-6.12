#!/bin/bash
# 二分驱动组。用法: bisect-group.sh A|B|C|D|ALL-A|ALL-B|ALL-C
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

GROUP="${1:-}"
ALL="MTK_PMIC_WRAP MMC_MTK MTK_SCPSYS MTK_SCPSYS_PM_DOMAINS MEDIATEK_WATCHDOG MTK_IOMMU \
MTK_CMDQ MTK_CMDQ_MBOX PINCTRL_MT6765 COMMON_CLK_MT6765 COMMON_CLK_MT6765_AUDIOSYS \
COMMON_CLK_MT6765_CAMSYS COMMON_CLK_MT6765_IMGSYS COMMON_CLK_MT6765_MIPI0ASYS \
COMMON_CLK_MT6765_MMSYS COMMON_CLK_MT6765_VCODECSYS SERIAL_8250_MT6577 MTK_DEVAPC \
MFD_MT6397 REGULATOR_MT6357 RTC_DRV_MT6397"

GRP_A="PINCTRL_MT6765 COMMON_CLK_MT6765 COMMON_CLK_MT6765_AUDIOSYS COMMON_CLK_MT6765_CAMSYS \
COMMON_CLK_MT6765_IMGSYS COMMON_CLK_MT6765_MIPI0ASYS COMMON_CLK_MT6765_MMSYS COMMON_CLK_MT6765_VCODECSYS"
GRP_B="MTK_PMIC_WRAP MFD_MT6397 REGULATOR_MT6357 RTC_DRV_MT6397"
GRP_C="MMC_MTK MTK_SCPSYS MTK_SCPSYS_PM_DOMAINS MEDIATEK_WATCHDOG"
GRP_D="MTK_IOMMU MTK_CMDQ MTK_CMDQ_MBOX SERIAL_8250_MT6577 MTK_DEVAPC"

echo "=== 全部关掉 ==="
for k in $ALL; do scripts/config --file .config --disable "$k"; done

case "$GROUP" in
  A)   ON="$GRP_A" ;;
  B)   ON="$GRP_B" ;;
  C)   ON="$GRP_C" ;;
  D)   ON="$GRP_D" ;;
  ALL) ON="$ALL" ;;
  *)   echo "用法: $0 A|B|C|D|ALL"; exit 1 ;;
esac

echo "=== 打开组 $GROUP ==="
for k in $ON; do scripts/config --file .config --enable "$k"; echo "  + $k"; done
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1

echo
echo "=== 实际生效 ==="
for k in $ALL; do
  v=$(grep -E "^CONFIG_${k}=" .config 2>/dev/null | head -1)
  [ -n "$v" ] && echo "  $v"
done

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image.gz >/tmp/build-g$GROUP.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -25 /tmp/build-g$GROUP.log; exit 1; }
cp arch/arm64/boot/Image.gz "$OUT/Image-g$GROUP.gz"
echo "  → $OUT/Image-g$GROUP.gz"
