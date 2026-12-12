#!/bin/bash
# 查原厂 DTB 里 0x47C80000 / 0x47C90000 / 0x47D70000 这几块是否已被 reserved-memory 保留
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/dtb-check
mkdir -p "$W"
dtc -I dtb -O dts "$OUT/stock.dtb" -o "$W/stock.dts" 2>/dev/null

echo "=== 1) reserved-memory 下的所有节点与区间 ==="
awk '/reserved-memory \{/,/^\t\};/' "$W/stock.dts" | grep -E '^\t\t[a-z0-9_@-]+ \{|reg = ' | head -60

echo
echo "=== 2) 含 0x47c 或 0x47d 的 reg（找 ram console / minidump / aee）==="
grep -n -E '0x47c[89abcdef]|0x47d[0-9a-f]' "$W/stock.dts" | head -20

echo
echo "=== 3) memory 节点 ==="
grep -n -A4 'memory@' "$W/stock.dts" | head -20

echo
echo "=== 4) chosen 里全部属性 ==="
awk '/^\tchosen \{/,/^\t\};/' "$W/stock.dts"

echo
echo "=== 5) ramoops 节点 ==="
grep -n -B2 -A8 'ramoops' "$W/stock.dts" | head -30
