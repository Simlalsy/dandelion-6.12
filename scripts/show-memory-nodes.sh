#!/bin/bash
set -u
D=/root/src/dtb-check/stock.dts
echo "=== memory 节点 ==="
grep -n -A6 'device_type = "memory"' "$D" | head -40
echo
echo "=== 所有 memory@ 行 ==="
grep -n 'memory@' "$D" | head -10
echo
echo "=== 0x47c9 是否出现在任何 reg 里 ==="
grep -n '0x47c9\|0x47C9' "$D" | head
echo
echo "=== 内核实际看到的内存范围（从 expdb 里的原厂 early log 找）==="
strings -a -n 12 /mnt/e/dandelion-6.12/out/expdb.bin | grep -i -E 'Memory:|memblock\]|reserved' | head -20
