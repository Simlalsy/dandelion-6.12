#!/bin/bash
# 二分法第 0 步：关掉所有 MTK 专用驱动，看内核能否跑完初始化
# 判据：panic=0 + rdinit=/nonexistent → 跑完初始化会 panic 并停住（logo 冻结）
#       卡在驱动里 → 看门狗复位（logo 继续闪）
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 关闭所有 MTK 专用驱动 ==="
scripts/config --file .config \
  --disable MTK_PMIC_WRAP \
  --disable MMC_MTK \
  --disable MTK_SCPSYS \
  --disable MTK_SCPSYS_PM_DOMAINS \
  --disable MEDIATEK_WATCHDOG \
  --disable MTK_IOMMU \
  --disable MTK_CMDQ \
  --disable MTK_CMDQ_MBOX \
  --disable PINCTRL_MT6765 \
  --disable COMMON_CLK_MT6765 \
  --disable COMMON_CLK_MT6765_AUDIOSYS \
  --disable COMMON_CLK_MT6765_CAMSYS \
  --disable COMMON_CLK_MT6765_IMGSYS \
  --disable COMMON_CLK_MT6765_MIPI0ASYS \
  --disable COMMON_CLK_MT6765_MMSYS \
  --disable COMMON_CLK_MT6765_VCODECSYS \
  --disable SERIAL_8250_MT6577 \
  --disable MTK_TIMER \
  --disable MTK_DEVAPC \
  --disable MFD_MT6397 \
  --disable REGULATOR_MT6357 \
  --disable RTC_DRV_MT6397
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1

echo "=== 核对：应该全部 NOT SET ==="
for k in MTK_PMIC_WRAP MMC_MTK MTK_SCPSYS MEDIATEK_WATCHDOG MTK_IOMMU MTK_CMDQ \
         PINCTRL_MT6765 COMMON_CLK_MT6765 SERIAL_8250_MT6577 MTK_TIMER MFD_MT6397 REGULATOR_MT6357; do
  v=$(grep -E "^CONFIG_${k}=" .config 2>/dev/null || echo "off")
  printf '  %-28s %s\n' "$k" "$v"
done

echo
echo "=== 保留项 ==="
for k in CONFIG_ARCH_MEDIATEK CONFIG_MTK_KMSG_DUMP CONFIG_ARM_ARCH_TIMER CONFIG_SERIAL_8250 \
         CONFIG_PSTORE CONFIG_PSTORE_RAM CONFIG_PSTORE_BLK; do
  printf '  %-30s %s\n' "$k" "$(grep -E "^${k}=" .config 2>/dev/null || echo 'off')"
done

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image.gz >/tmp/build-v0.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -25 /tmp/build-v0.log; exit 1; }
ls -lh arch/arm64/boot/Image.gz
cp arch/arm64/boot/Image.gz "$OUT/Image-v0.gz"
echo "  → $OUT/Image-v0.gz"
