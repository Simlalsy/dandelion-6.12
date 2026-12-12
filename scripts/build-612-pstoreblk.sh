#!/bin/bash
# 把日志通道从"内存保留区"改成"ffu 分区"（8MB、全零、无人使用）
# 原因：recovery 自己一启动就往 0x47c90000 注册 ramoops console，会覆盖掉 6.12 留下的证据
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$K" || exit 1
export PATH=/root/tc/neutron/bin:$PATH

echo "=== 打开 pstore_blk ==="
scripts/config --enable PSTORE_BLK            || true
scripts/config --enable PSTORE_BLK_BLOCK      || true
scripts/config --enable PSTORE              || true
scripts/config --enable PSTORE_CONSOLE      || true
scripts/config --enable PSTORE_PMSG         || true
make ARCH=arm64 LLVM=1 olddefconfig >/tmp/blk-cfg.log 2>&1
echo "  rc=$?"
grep -E '^CONFIG_(PSTORE|PSTORE_|BLK_DEV)' .config | grep -i pstore | sort
echo "--- 检查 PSTORE_BLK 是否真的开了 ---"
grep -E 'PSTORE_BLK' .config

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j"$(nproc)" Image >/tmp/blk-build.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { grep -iE 'error' /tmp/blk-build.log | head -10; exit 1; }
cp arch/arm64/boot/Image.gz "$OUT/Image-pstoreblk.gz"
ls -l "$OUT/Image-pstoreblk.gz"
