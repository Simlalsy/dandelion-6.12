#!/bin/bash
set -u
mkdir -p /root/src/refs
echo "=== 抓参考实现 splashlog.c ==="
curl -fsSL "https://raw.githubusercontent.com/sm7675-mainline-android/kernel_common/oneplus/sm7675-6.18/drivers/misc/splashlog.c" -o /root/src/refs/splashlog.c
echo "  rc=$?"
wc -l /root/src/refs/splashlog.c 2>/dev/null

echo
echo "=== 参考实现全文 ==="
cat /root/src/refs/splashlog.c 2>/dev/null

echo
echo "=== LK DT 里 chosen 的 videolfb 参数 ==="
D=/root/src/lk-dt/lk.dts
grep -E 'videolfb' "$D" | head -20
