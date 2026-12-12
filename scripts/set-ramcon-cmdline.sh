#!/bin/bash
# 在 ramcon DTB 上设置 chosen/bootargs：打开全部日志（去掉原厂的 quiet loglevel=0）
set -u
OUT=/mnt/e/dandelion-6.12/out
CP=/root/src/dtb-ramcon/final.dtb
cp "$OUT/stock-ramcon.dtb" "$CP"

CMDLINE="$1"
echo "=== 改前 ==="
fdtget -t s "$CP" /chosen bootargs 2>&1
fdtput -t s "$CP" /chosen bootargs "$CMDLINE" || exit 1
echo "=== 改后 ==="
fdtget -t s "$CP" /chosen bootargs

echo
echo "=== 校验 dtb 可解析 ==="
dtc -I dtb -O dts "$CP" >/dev/null 2>&1 && echo "  OK" || { echo "  FAILED"; exit 1; }

cp "$CP" "$OUT/stock-ramcon-cmd.dtb"
echo "  → $OUT/stock-ramcon-cmd.dtb"
ls -l "$OUT/stock-ramcon-cmd.dtb"
