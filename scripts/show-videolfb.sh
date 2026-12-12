#!/bin/bash
set -u
D=/root/src/lk-dt/lk.dts

echo "=== chosen 节点里所有 videolfb / fb 相关属性 ==="
awk '/^\tchosen \{/,/^\t\};/' "$D" | grep -E 'videolfb|fb_|vram|islcm|lcm' 

echo
echo "=== 逐条解析（32 位十六进制对）==="
awk '/^\tchosen \{/,/^\t\};/' "$D" | grep -E 'atag,videolfb' | while read -r line; do
  echo "$line"
done

echo
echo "=== mblock-14-framebuffer 原文 ==="
awk '/mblock-14-framebuffer \{/,/\};/' "$D"

echo
echo "=== 参考实现里渲染/字体相关的关键片段 ==="
grep -n 'font_vga_8x16\|find_font\|SL_FG\|write_pixel\|sl_putc\|sl_render\|sl_draw\|u32 \*\|writel' /root/src/refs/splashlog.c 2>/dev/null | head -30
