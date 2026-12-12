#!/bin/bash
# 读原厂 4.19 树里 dandelion 自己的板级文件（真机权威来源）
set +e
V=/root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek
echo "=== 目录 ==="
ls -la $V | head -20
echo
echo "=== dandelion/ 子目录 ==="
ls -la $V/dandelion 2>/dev/null
echo
echo "=== dandelion.dts 全文 ==="
cat -n $V/dandelion.dts
