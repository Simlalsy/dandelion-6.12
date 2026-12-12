#!/bin/bash
# 打开 pstore_blk，让内核把完整 dmesg 写到 ffu 分区（mmcblk0p6，8MB 全零未使用）
# 这样 panic 后数据落在 eMMC 上，recovery 可以直接 dd 出来，不受 DRAM 是否保留影响
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 1) 配置 ==="
scripts/config --file .config \
  --enable  PSTORE_BLK \
  --enable  PSTORE_ZONE \
  --set-str PSTORE_BLK_BLKDEV "/dev/mmcblk0p6" \
  --set-val PSTORE_BLK_KMSG_SIZE 4096 \
  --set-val PSTORE_BLK_PMSG_SIZE 1024 \
  --set-val PSTORE_BLK_CONSOLE_SIZE 1024
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
for k in CONFIG_PSTORE CONFIG_PSTORE_BLK CONFIG_PSTORE_ZONE CONFIG_PSTORE_BLK_BLKDEV \
         CONFIG_PSTORE_BLK_KMSG_SIZE CONFIG_PSTORE_BLK_CONSOLE_SIZE; do
  printf '  %-32s %s\n' "$k" "$(grep -E "^${k}=" .config 2>/dev/null || echo 'NOT SET')"
done

echo
echo "=== 2) 增量重建 Image.gz ==="
START=$(date +%s)
make ARCH=arm64 LLVM=1 -j16 Image.gz >/tmp/build-pstore.log 2>&1
RC=$?
echo "  rc=$RC  耗时 $(( ${SECONDS} )) 秒"
[ $RC -ne 0 ] && { tail -25 /tmp/build-pstore.log; exit 1; }
ls -lh arch/arm64/boot/Image.gz
cp arch/arm64/boot/Image.gz "$OUT/Image.gz"

echo
echo "=== 3) 确认 pstore_blk 编进内核 ==="
strings vmlinux 2>/dev/null | grep -c 'pstore/blk' || true
grep -c 'pstore_blk' System.map 2>/dev/null || true
