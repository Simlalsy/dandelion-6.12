#!/bin/bash
# 生成 dandelion 6.12 defconfig：arm64 defconfig + MT6765 起机必需项
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== 0) 先查真实 Kconfig 符号名 ==="
for pat in PINCTRL_MT6765 COMMON_CLK_MT6765 MMC_MTK SERIAL_8250_MT6577 MTK_PMIC_WRAP \
           MTK_SCPSYS_PM_DOMAINS MTK_SCPSYS MEDIATEK_WATCHDOG MFD_MT6397 REGULATOR_MT6357 RTC_DRV_MT6397 \
           MTK_CMDQ MTK_IOMMU MTK_TIMER MTK_DEVAPC MTK_EFUSE; do
  sym=$(grep -rhoE "^config ${pat}[A-Z0-9_]*" --include=Kconfig . 2>/dev/null | sort -u | head -3 | tr '\n' ' ')
  printf '  %-22s %s\n' "$pat" "${sym:-（未找到）}"
done

echo
echo "=== 1) defconfig 基线 ==="
make ARCH=arm64 LLVM=1 defconfig >/dev/null 2>&1 && echo "  ok"

echo
echo "=== 2) 写入片段 ==="
cat > /tmp/dand.frag <<'FRAG'
CONFIG_ARCH_MEDIATEK=y
CONFIG_PINCTRL_MT6765=y
CONFIG_COMMON_CLK_MT6765=y
CONFIG_COMMON_CLK_MT6765_AUDIOSYS=y
CONFIG_COMMON_CLK_MT6765_CAMSYS=y
CONFIG_COMMON_CLK_MT6765_IMGSYS=y
CONFIG_COMMON_CLK_MT6765_MIPI0ASYS=y
CONFIG_COMMON_CLK_MT6765_MMSYS=y
CONFIG_COMMON_CLK_MT6765_VCODECSYS=y
CONFIG_MTK_PMIC_WRAP=y
CONFIG_MMC_MTK=y
CONFIG_SERIAL_8250_MT6577=y
CONFIG_MTK_SCPSYS_PM_DOMAINS=y
CONFIG_MEDIATEK_WATCHDOG=y
CONFIG_MFD_MT6397=y
CONFIG_REGULATOR_MT6357=y
CONFIG_RTC_DRV_MT6397=y
CONFIG_MTK_CMDQ=y
CONFIG_MTK_IOMMU=y
CONFIG_MTK_TIMER=y
CONFIG_PSTORE=y
CONFIG_PSTORE_RAM=y
CONFIG_PSTORE_CONSOLE=y
CONFIG_PSTORE_PMSG=y
CONFIG_PSTORE_COMPRESS=y
CONFIG_PSTORE_DEFLATE_COMPRESS=y
CONFIG_F2FS_FS=y
CONFIG_EXT4_FS=y
FRAG

scripts/kconfig/merge_config.sh -m -O . .config /tmp/dand.frag >/dev/null 2>&1
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
echo "  olddefconfig ok"

echo
echo "=== 3) 核对生效情况 ==="
for k in CONFIG_ARCH_MEDIATEK CONFIG_PINCTRL_MT6765 CONFIG_COMMON_CLK_MT6765 CONFIG_MTK_PMIC_WRAP \
         CONFIG_MMC_MTK CONFIG_SERIAL_8250_MT6577 CONFIG_MTK_SCPSYS_PM_DOMAINS CONFIG_MEDIATEK_WATCHDOG \
         CONFIG_MFD_MT6397 CONFIG_REGULATOR_MT6357 CONFIG_RTC_DRV_MT6397 CONFIG_MTK_CMDQ \
         CONFIG_MTK_IOMMU CONFIG_PSTORE CONFIG_PSTORE_RAM CONFIG_PSTORE_CONSOLE CONFIG_PSTORE_PMSG \
         CONFIG_F2FS_FS; do
  v=$(grep -E "^${k}=" .config 2>/dev/null || echo "NOT SET")
  printf '  %-32s %s\n' "$k" "$v"
done

echo
echo "=== 4) 保存 defconfig ==="
cp .config arch/arm64/configs/dandelion_defconfig
echo "  $(wc -l < arch/arm64/configs/dandelion_defconfig) 行"
