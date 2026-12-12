#!/bin/bash
# 把内核 cmdline 直接写进 DTB 的 chosen/bootargs
# 原厂 DTB 里是 "quiet loglevel=0"，把输出全压掉了，而且 LK 拼接时它在最前面
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/dtb-cmdline
mkdir -p "$W"

CMDLINE="$1"
echo "=== 目标 cmdline ==="
echo "  $CMDLINE"

cp "$OUT/stock.dtb" "$W/stock-cmd.dtb"

echo
echo "=== 改前 ==="
fdtget -t s "$W/stock-cmd.dtb" /chosen bootargs

fdtput -t s "$W/stock-cmd.dtb" /chosen bootargs "$CMDLINE"
echo "  rc=$?"

echo
echo "=== 改后 ==="
fdtget -t s "$W/stock-cmd.dtb" /chosen bootargs

echo
echo "=== 校验 dtb ==="
dtc -I dtb -O dts "$W/stock-cmd.dtb" >/dev/null 2>&1 && echo "  OK" || echo "  FAILED"

cp "$W/stock-cmd.dtb" "$OUT/stock-cmd.dtb"
ls -l "$OUT/stock-cmd.dtb"
