#!/bin/bash
set -u
for R in /root/src/dandelion-4.19-purity /root/src/blossom-4.19-universal; do
  echo "##############################################################"
  echo "## $(basename "$R")"
  echo "##############################################################"
  cd "$R" || continue

  echo "=== README.md (前 80 行) ==="
  head -80 README.md 2>/dev/null

  echo
  echo "=== docs/ 目录 ==="
  ls -1 docs 2>/dev/null | head -20

  echo
  echo "=== build-tools/ ==="
  ls -1 build-tools 2>/dev/null | head -20

  echo
  echo "=== blossom_defconfig 里 MTK 平台关键项 ==="
  for k in ARCH_MEDIATEK MTK_PMIC_WRAP MMC_MTK MTK_SCPSYS MEDIATEK_WATCHDOG MTK_IOMMU MTK_CMDQ MTK_TIMER PINCTRL_MT6765 COMMON_CLK_MT6765 SERIAL_8250_MT6577 MFD_MT6397 REGULATOR_MT6357 RTC_DRV_MT6397 MTK_RAM_CONSOLE MTK_AEE_MRDUMP; do
    v=$(grep -E "^CONFIG_${k}=" arch/arm64/configs/blossom_defconfig 2>/dev/null | head -1)
    printf '     %-28s %s\n' "$k" "${v:-(not set)}"
  done

  echo
  echo "=== 内核大小参考：是否已构建过 ==="
  ls -l arch/arm64/boot/Image* 2>/dev/null | head -5

  echo
done
