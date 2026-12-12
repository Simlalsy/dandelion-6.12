#!/bin/bash
A=/root/src/ack-6.12
cd "$A" || exit 1
echo "=== 是否有编译在跑 ==="
ps -eo pid,etime,comm | grep -E 'make|clang|ld\.lld' | head -6 || echo "(无)"
echo
echo "=== Image / Image.gz ==="
ls -lh arch/arm64/boot/Image arch/arm64/boot/Image.gz 2>/dev/null || echo "(无)"
echo
echo "=== dandelion.dtb ==="
ls -lh arch/arm64/boot/dts/mediatek/dandelion.dtb 2>/dev/null || echo "(无)"
echo
echo "=== 当前内核版本 ==="
head -4 Makefile | tr '\n' ' '; echo
echo
echo "=== .config 是否存在 ==="
ls -l .config 2>/dev/null | head -1
