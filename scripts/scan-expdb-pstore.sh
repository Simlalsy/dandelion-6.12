#!/bin/bash
F=/mnt/e/dandelion-6.12/out/expdb-pstore-now.bin
echo "文件大小: $(stat -c%s "$F")"
echo
echo "=== 前 64 字节 ==="
head -c 64 "$F" | od -c | head -4
echo
echo "=== 偏移 0x0a00 附近（expdb 绝对 0x1a00）==="
dd if="$F" bs=1 skip=$((0xa00)) count=64 2>/dev/null | od -c | head -4
echo
echo "=== 关键字统计 ==="
for k in "6.12" "Linux version" "dandelion" "ramoops" "Booting Linux" "pstore" "DBGC" "1796614861"; do
  n=$(grep -a -c -o -- "$k" "$F" 2>/dev/null | head -1)
  printf "  %-18s %s\n" "$k" "${n:-0}"
done
echo
echo "=== 出现过的 Linux version 行（最多 6 条）==="
grep -a -o 'Linux version [0-9][^ ]*[^\\]*' "$F" 2>/dev/null | head -6
echo
echo "=== 最长可打印字符串前 25 条 ==="
strings -n 12 "$F" | head -25
