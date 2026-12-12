#!/bin/bash
set -u
R=/root/src/dandelion-4.19-purity
echo "=== tag_videolfb 结构定义 ==="
grep -rn 'struct tag_videolfb' --include=*.h "$R" 2>/dev/null | head -5
f=$(grep -rln 'struct tag_videolfb {' --include=*.h "$R" 2>/dev/null | head -1)
echo "  文件: $f"
[ -n "$f" ] && awk '/struct tag_videolfb \{/,/\};/' "$f"

echo
echo "=== 谁解析它、怎么算出 lcm 参数 ==="
grep -rn 'videolfb\|vramSize\|fb_base_l' --include=*.c "$R/drivers/misc/mediatek" 2>/dev/null | grep -v '^Binary' | head -20

echo
echo "=== lcm 参数里的分辨率与 bpp 定义（找 dandelion 的 lcm）==="
find "$R/drivers/misc/mediatek/lcm" -maxdepth 1 -type d -iname '*36525*' -o -maxdepth 1 -type d -iname '*nt36525*' 2>/dev/null | head
ls "$R/drivers/misc/mediatek/lcm" 2>/dev/null | grep -i 36525 | head
