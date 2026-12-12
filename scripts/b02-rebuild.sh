#!/bin/bash
# 重新安装 + 编译 dandelion.dtb，并把 dtb 复制到 E:\dandelion-6.12\out
set -e
K=/root/src/ack-6.12
D=$K/arch/arm64/boot/dts/mediatek
SRC=/mnt/e/dandelion-6.12/scripts/staging/dandelion.dts
OUT=/mnt/e/dandelion-6.12/out

cp -f "$SRC" "$D/dandelion.dts"

echo "=== 编译 ==="
cd $K
make ARCH=arm64 LLVM=1 mediatek/dandelion.dtb 2>&1 | tail -30

echo
echo "=== 产物 ==="
ls -l $D/dandelion.dtb
mkdir -p "$OUT"
cp -f $D/dandelion.dtb "$OUT/dandelion.dtb"
ls -l "$OUT/dandelion.dtb"
sha256sum "$OUT/dandelion.dtb"
