#!/bin/bash
# 分析 LK 实际交给内核的 DT（/sys/firmware/fdt）
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/lk-dt
rm -rf "$W"; mkdir -p "$W"

dtc -I dtb -O dts "$OUT/lk-fdt.dtb" -o "$W/lk.dts" 2>/dev/null || { echo "dtc 失败"; exit 1; }

echo "=== 大小对比 ==="
printf '  boot.img 里的 dtb : %s 字节\n' "$(stat -c%s "$OUT/stock.dtb")"
printf '  LK 交给内核的 dtb : %s 字节\n' "$(stat -c%s "$OUT/lk-fdt.dtb")"

echo
echo "=== chosen/bootargs（LK 最终的 cmdline 基座）==="
awk '/^\tchosen \{/,/^\t\};/' "$W/lk.dts" | grep -E 'bootargs|ram_console' | head -5

echo
echo "=== chosen 里的 ram_console 属性（struct mem_desc_t: start,size,def_type,offset）==="
awk '/^\tchosen \{/,/^\t\};/' "$W/lk.dts" | grep -A2 'ram_console'

echo
echo "=== reserved-memory 关键块 ==="
awk '/^\treserved-memory \{/,/^\t\};/' "$W/lk.dts" | grep -E '^\t\t(mblock-(9|10|11|12|13|14)|zone-movable)|reg = ' | head -40

echo
echo "=== memory 节点 ==="
awk '/device_type = "memory"/{print prev; print; getline; print} {prev=$0}' "$W/lk.dts" | head -6
grep -n -B3 'device_type = "memory"' "$W/lk.dts" | head -12

echo
echo "=== 是否有 mtk,pstore / minirdump 之类节点 ==="
grep -n 'mblock-1[1234]' "$W/lk.dts" | head -10
