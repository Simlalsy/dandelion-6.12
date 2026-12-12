#!/bin/bash
# 重建带 ram console 保留区的 DTB
set -u
W=/root/src/dtb-ramcon
OUT=/mnt/e/dandelion-6.12/out
rm -rf "$W"; mkdir -p "$W"

dtc -I dtb -O dts "$OUT/stock.dtb" -o "$W/in.dts" 2>/dev/null || exit 1
python3 /mnt/e/dandelion-6.12/scripts/insert-ramcon-dts.py "$W/in.dts" "$W/out.dts" || exit 1
dtc -I dts -O dtb "$W/out.dts" -o "$OUT/stock-ramcon.dtb" 2>&1 | head -5

echo "--- reserved-memory 头部 ---"
dtc -I dtb -O dts "$OUT/stock-ramcon.dtb" 2>/dev/null | grep -A6 "reserved-memory {" | head -12
echo "--- 我们的节点 ---"
dtc -I dtb -O dts "$OUT/stock-ramcon.dtb" 2>/dev/null | grep -A4 "mtk-ram-console"
echo "--- 文件 ---"
ls -l "$OUT/stock-ramcon.dtb" "$OUT/stock.dtb"
