#!/bin/bash
# 交付前状态确认：干净重编、校验、同步副本
set -e
K=/root/src/ack-6.12
D=$K/arch/arm64/boot/dts/mediatek
OUT=/mnt/e/dandelion-6.12/out

echo "=== 1. 强制重编（确认 0 warning）==="
touch $D/dandelion.dts
cd $K
make ARCH=arm64 LLVM=1 mediatek/dandelion.dtb 2>&1 | tail -20

echo
echo "=== 2. Makefile 条目 ==="
sed -n '90,96p' $D/Makefile

echo
echo "=== 3. 文件状态 ==="
ls -l $D/dandelion.dts $D/dandelion.dtb

echo
echo "=== 4. 同步到 out/ ==="
cp -f $D/dandelion.dtb $OUT/dandelion.dtb
cp -f $D/dandelion.dts $OUT/dandelion.dts
ls -l $OUT/dandelion.dtb $OUT/dandelion.dts

echo
echo "=== 5. sha256（树内 vs out）==="
sha256sum $D/dandelion.dtb $OUT/dandelion.dtb

echo
echo "=== 6. staging 与树内是否一致 ==="
diff -q /mnt/e/dandelion-6.12/scripts/staging/dandelion.dts $D/dandelion.dts && echo IDENTICAL

echo
echo "=== 7. dts 行数 ==="
wc -l $D/dandelion.dts
