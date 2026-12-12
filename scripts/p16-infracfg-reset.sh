#!/bin/bash
# infracfg 是否在 6.12 里带 reset 描述；为 pwrap resets 找合法来源
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. clk-mt6765.c 660-700 行（rst_bar_mask 上下文）==="
sed -n '655,700p' drivers/clk/mediatek/clk-mt6765.c

echo
echo "=== B. clk-mt6765.c 里 mtk_clk_desc 的定义（infracfg / topckgen / apmixed）==="
grep -n -A8 'static const struct mtk_clk_desc' drivers/clk/mediatek/clk-mt6765.c

echo
echo "=== C. 6.12 里 mtk_clk_desc 是否支持 reset 字段 ==="
grep -n 'struct mtk_clk_desc' -A12 include/linux/clk-provider.h 2>/dev/null | head -30

echo
echo "=== D. 有没有 mtk_clk_rst_desc 这种结构 ==="
grep -rn 'mtk_clk_rst_desc' include/linux/ drivers/clk/mediatek/*.h 2>/dev/null | head
