#!/bin/bash
# 把 staging 的 dandelion.dts 装进内核树、补 Makefile、编译、反编译校验
set -e
K=/root/src/ack-6.12
D=$K/arch/arm64/boot/dts/mediatek
SRC=/mnt/e/dandelion-6.12/scripts/staging/dandelion.dts
OUT=/mnt/e/dandelion-6.12/out

echo "=== 1. 安装 dts ==="
cp -f "$SRC" "$D/dandelion.dts"
ls -l "$D/dandelion.dts"
sha256sum "$D/dandelion.dts"

echo
echo "=== 2. 补 Makefile（幂等）==="
if grep -q 'dandelion\.dtb' "$D/Makefile"; then
  echo "already present:"
else
  sed -i 's|^dtb-$(CONFIG_ARCH_MEDIATEK) += mt6765-nokia-roo.dtb$|dtb-$(CONFIG_ARCH_MEDIATEK) += mt6765-nokia-roo.dtb\ndtb-$(CONFIG_ARCH_MEDIATEK) += dandelion.dtb|' "$D/Makefile"
  echo "inserted"
fi
grep -n 'mt6765-nokia-roo\|dandelion' "$D/Makefile"

echo
echo "=== 3. 编译 ==="
cd $K
make ARCH=arm64 LLVM=1 mediatek/dandelion.dtb 2>&1 | tail -40

echo
echo "=== 4. 产物 ==="
ls -l $D/dandelion.dtb
