#!/bin/bash
set -u
cd /mnt/e/dandelion-6.12/out || exit 1

echo "=== 三次导出的 expdb 是否相同 ==="
sha256sum expdb-ramcon.bin expdb-t12b.bin expdb-t15.bin 2>/dev/null

echo
echo "=== expdb 头部 64 字节 ==="
for f in expdb-ramcon.bin expdb-t12b.bin expdb-t15.bin; do
  printf '%-22s ' "$f"
  od -An -tx1 -N64 "$f" 2>/dev/null | tr -d '\n' | cut -c1-110
  echo
done

echo
echo "=== expdb 里最先出现的可读字符串（应为 LK/内核日志开头）==="
strings -a -n 8 expdb-t15.bin 2>/dev/null | head -20

echo
echo "=== 有没有出现本次测试特有的字符串 ==="
for p in MTKRC001 ignore_loglevel t15 ramcon; do
  printf '  %-16s %s\n' "$p" "$(grep -c -a "$p" expdb-t15.bin 2>/dev/null || echo 0)"
done

echo
echo "=== RAM_CONSOLE 段落（LK 的 dump 记录）==="
strings -a -n 12 expdb-t15.bin 2>/dev/null | grep -i 'RAM_CONSOLE\|kedump' | head -20
