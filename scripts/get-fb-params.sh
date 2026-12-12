#!/bin/bash
set -u
OUT=/mnt/e/dandelion-6.12/out

echo "=== atag,videolfb 各字段的精确数值（fdtget -t x）==="
for p in \
  "atag,videolfb" \
  "atag,videolfb-fb_base_h" \
  "atag,videolfb-fb_base_l" \
  "atag,videolfb-vramSize" \
  "atag,videolfb-fps" \
  "atag,videolfb-islcmfound" \
  "atag,videolfb-islcm_inited" ; do
  v=$(fdtget -t x "$OUT/lk-fdt.dtb" /chosen "$p" 2>/dev/null || echo "(无)")
  printf '  %-32s %s\n' "$p" "$v"
done

echo
echo "=== 原厂 4.19 内核日志里的 Framebuffer 打印（最权威）==="
strings -a -n 20 "$OUT/expdb-t16.bin" | grep -i 'framebuffer' | head -20

echo
echo "=== 日志里 lcm / 分辨率 相关 ==="
strings -a -n 16 "$OUT/expdb-t16.bin" | grep -iE 'lcm|720|1600|dsi' | head -25
