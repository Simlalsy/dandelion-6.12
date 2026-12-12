#!/bin/bash
# 修正致命的 VA/PA 位宽配置：A53 是 ARMv8.0-A，不支持 LVA(52-bit VA)
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== 修改前 ==="
grep -E '^CONFIG_ARM64_(VA|PA)_BITS' .config

# 用 scripts/config 精确改
scripts/config --file .config \
  --disable ARM64_VA_BITS_52 \
  --disable ARM64_PA_BITS_52 \
  --enable  ARM64_VA_BITS_39 \
  --enable  ARM64_PA_BITS_48

make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1

echo "=== 修改后 ==="
grep -E '^CONFIG_ARM64_(VA|PA)_BITS' .config

echo
echo "=== 顺带核对几个 Android/GKI 关键项 ==="
for k in CONFIG_ARM64_VA_BITS CONFIG_ARM64_PA_BITS CONFIG_ARM64_4K_PAGES CONFIG_ARM64_PAN \
         CONFIG_ARM64_SW_TTBR0_PAN CONFIG_ARM64_LSE_ATOMICS CONFIG_ARM64_USE_LSE_ATOMICS \
         CONFIG_ARM64_ERRATUM_843419 CONFIG_ARM64_ERRATUM_1742098 \
         CONFIG_SERIAL_EARLYCON CONFIG_SERIAL_8250_MT6577; do
  printf '  %-32s %s\n' "$k" "$(grep -E "^(# )?${k}[= ]" .config 2>/dev/null | head -1)"
done

echo
echo "=== 保存 defconfig ==="
cp .config arch/arm64/configs/dandelion_defconfig
echo "  $(wc -l < arch/arm64/configs/dandelion_defconfig) 行"
