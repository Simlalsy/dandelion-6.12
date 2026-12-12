#!/bin/bash
set -u
cd /mnt/e/dandelion-6.12/out || exit 1
echo "=== 各次 dump 里 LK 记录的当前时间（判断 LK 是否重新运行过）==="
for f in expdb-ramcon.bin expdb-t12b.bin expdb-t15.bin expdb-t16.bin; do
  printf '%-20s ' "$f"
  s=$(strings -a -n 12 "$f" 2>/dev/null | grep -m1 'kedump: current time')
  if [ -n "$s" ]; then echo "$s"; else echo "(none)"; fi
done

echo
echo "=== boot_reason 记录 ==="
for f in expdb-t15.bin expdb-t16.bin; do
  printf '%-20s ' "$f"
  s=$(strings -a -n 8 "$f" 2>/dev/null | grep -m1 'kedump: boot_reason')
  if [ -n "$s" ]; then echo "$s"; else echo "(none)"; fi
done
