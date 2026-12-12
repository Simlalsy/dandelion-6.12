#!/bin/bash
# MSDC 时钟 id 是否存在、mtk-sd 需要哪些可选属性、pwrap reset 结论
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. mt6765-clk.h 里的 MSDC 相关 id ==="
grep -n 'MSDC\|MSDCPLL\|SYSPLL1_D2' include/dt-bindings/clock/mt6765-clk.h

echo
echo "=== B. clk-mt6765.c 里 MSDC50_0 mux 的默认父 ==="
grep -n 'MSDC50_0\|msdc50' drivers/clk/mediatek/clk-mt6765.c | head -20

echo
echo "=== C. mtk-sd 里 mt6765 分支对 DT 属性的额外要求 ==="
grep -n 'hs400-ds-delay\|mediatek,hs400\|of_property_read.*"mediatek\|assigned-clock' drivers/mmc/host/mtk-sd.c | head -30

echo
echo "=== D. mtk-sd probe 里对 clock 名字的要求 ==="
grep -n 'clk_bulk\|devm_clk_get\|"source"\|"hclk"' drivers/mmc/host/mtk-sd.c | head -20
