#!/bin/bash
# 探查两个 4.19 基准仓库里的设备支持内容
set -u
P=/root/src/dandelion-4.19-purity
U=/root/src/blossom-4.19-universal

for R in "$P" "$U"; do
  echo "=============================================================="
  echo "== $(basename "$R")"
  echo "=============================================================="
  cd "$R" || continue

  echo "--- 顶层 README / 文档 ---"
  ls -1 | grep -iE 'readme|note|doc|howto|build' | head -10

  echo "--- dandelion 目录 ---"
  ls -1 arch/arm64/boot/dts/mediatek/dandelion/ 2>/dev/null | head -30

  echo "--- dandelion.dts 头部 ---"
  head -25 arch/arm64/boot/dts/mediatek/dandelion.dts 2>/dev/null

  echo "--- dandelion.dts 行数 ---"
  wc -l arch/arm64/boot/dts/mediatek/dandelion.dts 2>/dev/null

  echo "--- 构建脚本 ---"
  ls -1 scripts/*.sh build*.sh *.sh 2>/dev/null | head -10

  echo "--- stock_defconfig 里关键的 arch / boot 选项 ---"
  for k in ARM64_VA_BITS ARM64_PA_BITS ARM64_4K_PAGES EFI ARM64_VA_BITS_39 ARM64_VA_BITS_48 ARM64_PA_BITS_48 ARM64_PA_BITS_52 RANDOMIZE_BASE RELOCATABLE ARM64_ERRATUM PHYS_OFFSET; do
    grep -E "^CONFIG_${k}[= ]" arch/arm64/configs/stock_defconfig 2>/dev/null | head -2 | sed 's/^/     /'
  done

  echo "--- 是否有 lk / boot 相关脚本或文档 ---"
  grep -rl -i 'mkbootimg\|boot.img\|lk\b' --include='*.sh' --include='*.md' . 2>/dev/null | head -8
  echo
done
