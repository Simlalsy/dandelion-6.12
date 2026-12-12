#!/bin/bash
echo "=== 时间 ==="; date
echo "=== 构建进程 ==="
ps -eo pid,etime,comm | grep -E 'clang|make|ld\.lld' | head -6
echo "=== 日志尾 ==="
tail -3 /tmp/ack-build.log 2>/dev/null
echo "=== 日志行数 ==="
grep -c '' /tmp/ack-build.log 2>/dev/null
echo "=== 产物 ==="
ls -lh /root/src/ack-6.12/arch/arm64/boot/Image /root/src/ack-6.12/arch/arm64/boot/Image.gz 2>/dev/null || echo "(Image 未生成)"
echo "=== defconfig 日志尾 ==="
tail -3 /tmp/ack-defconfig.log 2>/dev/null
echo "=== .config 里 MT6765 相关 ==="
grep -E 'MT6765|MTK_|MEDIATEK' /root/src/ack-6.12/.config 2>/dev/null | head -20
