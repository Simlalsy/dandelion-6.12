#!/bin/bash
# 确认 mt6357 由哪个 MFD 驱动绑定、是否需要 interrupts；以及 apmixedsys 是否注册 ULPOSC1
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. 谁绑定 mediatek,mt6357 ==="
grep -rn '"mediatek,mt6357"' drivers/mfd/ drivers/regulator/ 2>/dev/null | grep -v Binary

echo
echo "=== B. mt6397-core.c 对 mt6357 的处理 ==="
grep -n 'mt6357\|MT6357\|mt6358\|of_match' drivers/mfd/mt6397-core.c | head -30

echo
echo "=== C. mt6358-irq.c 是否含 mt6357 ==="
grep -n 'mt6357\|mt6358\|compatible' drivers/mfd/mt6358-irq.c | head -10

echo
echo "=== D. apmixedsys clk 表（是否含 ULPOSC1）==="
grep -n 'apmixed' drivers/clk/mediatek/clk-mt6765.c | head
sed -n '/clk_mt6765_apmixed_cg/,/^};/p' drivers/clk/mediatek/clk-mt6765.c | head -40

echo
echo "=== E. pm-domains 里 mt6765 的 data 是否完整 ==="
sed -n '600,640p' drivers/pmdomain/mediatek/mtk-pm-domains.c
echo '--- mt6765 data 定义 ---'
awk '/mt6765_scpsys_data/{f=1} f{print NR": "$0} f&&/^};/{exit}' drivers/pmdomain/mediatek/mtk-pm-domains.c | head -30
