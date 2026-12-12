#!/bin/bash
# 构建用户基准仓库的 4.19 内核，用来验证"我们自己编译+打包的内核能否启动"这条链路
# 这是把"内核二进制的问题"和"打包/刷写流程的问题"分开的关键对照
set -u
R=/root/src/blossom-4.19-universal
OUT=/mnt/e/dandelion-6.12/out
cd "$R" || exit 1

echo "=== 编译器 ==="
clang --version | head -2
ld.lld --version | head -1
which aarch64-linux-gnu-gcc 2>/dev/null || echo "  (无 aarch64-linux-gnu-gcc，走 LLVM=1)"

echo
echo "=== defconfig (blossom_defconfig) ==="
make ARCH=arm64 LLVM=1 O=out-verify blossom_defconfig >/tmp/v-cfg.log 2>&1
echo "  rc=$?"
tail -3 /tmp/v-cfg.log

echo
echo "=== 关键配置核对 ==="
for k in ARM64_VA_BITS ARM64_PA_BITS EFI RANDOMIZE_BASE MTK_RAM_CONSOLE MEDIATEK_WATCHDOG MMC_MTK; do
  grep -E "^CONFIG_${k}[= ]" out-verify/.config 2>/dev/null | head -1 | sed 's/^/  /'
done

echo
echo "=== 编译 Image.gz（可能需要 10 分钟以上）==="
make ARCH=arm64 LLVM=1 O=out-verify -j"$(nproc)" \
  KCFLAGS="-mcpu=cortex-a53+crc+crypto" Image.gz >/tmp/v-build.log 2>&1
RC=$?
echo "  rc=$RC"
if [ $RC -ne 0 ]; then
  echo "--- 错误摘要 ---"
  grep -iE 'error|Error [0-9]' /tmp/v-build.log | head -20
  exit 1
fi

ls -l out-verify/arch/arm64/boot/Image.gz 2>/dev/null
cp out-verify/arch/arm64/boot/Image.gz "$OUT/Image-419verify.gz" 2>/dev/null && echo "  → $OUT/Image-419verify.gz"
if [ -f out-verify/arch/arm64/boot/Image ]; then
  printf '  解压后 %.2f MB\n' "$(echo "scale=4;$(stat -c%s out-verify/arch/arm64/boot/Image)/1048576"|bc)"
fi
