#!/bin/bash
# 分析 MTK expdb 分区内容，找 LK 崩溃原因
set -u
F=/mnt/e/dandelion-6.12/out/expdb.bin
echo "=== 文件 ==="
ls -l "$F"

echo
echo "=== 前 512 字节（头部）==="
xxd -l 512 "$F"

echo
echo "=== 搜索关键标记 ==="
for k in lk_crash EXPDB exception Exception PANIC panic KERNEL kernel 'boot reason' BOOT REASON ASSERT assert; do
  n=$(strings -a -n 4 "$F" | grep -c "$k" 2>/dev/null || true)
  printf '  %-14s 命中 %s\n' "$k" "${n:-0}"
done

echo
echo "=== 末尾 64 KB 的可读字符串（最新记录通常在后部）==="
tail -c 65536 "$F" | strings -a -n 5 | head -80

echo
echo "=== 全文里含 boot/reboot/reason 的字符串（最多 40 条）==="
strings -a -n 6 "$F" | grep -iE 'bootreason|reboot|boot_reason|lk_crash|wdt' | sort -u | head -40

echo
echo "=== 全文里含 exception/assert/vector 的字符串 ==="
strings -a -n 6 "$F" | grep -iE 'exception|assert|vector|fault|abort|prefetch|data abort' | sort -u | head -40
