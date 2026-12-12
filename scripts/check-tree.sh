#!/bin/bash
cd /root/src/ack-6.12 || exit 1
echo "=== drivers 下的改动 ==="
git status --porcelain | grep 'drivers/' | head -20
echo
echo "=== 全部改动统计 ==="
git diff --stat | tail -8
echo
echo "=== 未跟踪文件（dts/bindings）==="
git status --porcelain | grep '^??' | head -20
echo
echo "=== dandelion.dts 是否已生成 ==="
ls -l arch/arm64/boot/dts/mediatek/dandelion.dts 2>/dev/null || echo "(尚无)"
ls -l arch/arm64/boot/dts/mediatek/dandelion.dtb 2>/dev/null || echo "(无 dtb)"
echo
echo "=== 当前是否有编译在跑 ==="
ps -eo pid,etime,comm | grep -E 'make|clang' | head -5 || echo "(无)"
