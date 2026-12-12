#!/bin/bash
# 去掉所有可能卡住的观测组件，构造一个"绝对干净"的最小内核
# 排除：earlycon 挂死、pstore_blk/mtdump 在 late_initcall 卡住
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 关闭观测组件 ==="
scripts/config --file .config --disable PSTORE_BLK
scripts/config --file .config --disable PSTORE_RAM
scripts/config --file .config --disable MTK_KMSG_DUMP
scripts/config --file .config --disable PSTORE_CONSOLE
scripts/config --file .config --disable PSTORE_PMSG
scripts/config --file .config --disable PSTORE
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
for k in PSTORE PSTORE_RAM PSTORE_BLK MTK_KMSG_DUMP; do
  printf '  %-22s %s\n' "$k" "$(grep -E "^CONFIG_${k}=" .config 2>/dev/null || echo 'off')"
done

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image Image.gz >/tmp/build-clean.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -20 /tmp/build-clean.log; exit 1; }
SZ=$(stat -c%s arch/arm64/boot/Image)
printf '  Image %.2f MB（解压）\n' "$(echo "scale=4;$SZ/1048576"|bc)"
cp arch/arm64/boot/Image.gz "$OUT/Image-clean.gz"
echo "  → $OUT/Image-clean.gz"
