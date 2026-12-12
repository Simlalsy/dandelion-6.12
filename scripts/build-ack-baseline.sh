#!/bin/bash
# 基线验证：用 ACK android16-6.12 的 arm64 defconfig 做一次干净构建，确认工具链可用
set -e
cd /root/src/ack-6.12
echo "=== ACK 版本 ==="
head -4 Makefile | tr -d '\n'; echo
echo "=== 是否含 mt8365 支持 ==="
ls arch/arm64/boot/dts/mediatek/ | grep -c . || true
ls arch/arm64/boot/dts/mediatek/ | grep -iE 'mt8365|mt6765' || echo "(无 mt8365/mt6765)"
echo "=== 开始构建 arm64 defconfig (LLVM=1) ==="
export PATH=/usr/lib/ccache:$PATH
time make ARCH=arm64 LLVM=1 defconfig > /tmp/ack-defconfig.log 2>&1
time make ARCH=arm64 LLVM=1 -j16 Image dtbs > /tmp/ack-build.log 2>&1
echo "=== 构建结果 ==="
ls -lh arch/arm64/boot/Image 2>/dev/null
grep -iE 'error|warning: ' /tmp/ack-build.log | wc -l
tail -5 /tmp/ack-build.log
