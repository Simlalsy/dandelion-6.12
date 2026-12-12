#!/bin/bash
# pwrap reset 追根：git 历史 + rstc 用法 + infracfg 是否提供 reset
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. wrp->rstc 在驱动里的全部用法 ==="
grep -n 'rstc' drivers/soc/mediatek/mtk-pmic-wrap.c

echo
echo "=== B. git log -S pwrap_mt6765 ==="
git log --oneline -S 'pwrap_mt6765' -- drivers/soc/mediatek/mtk-pmic-wrap.c 2>/dev/null | head

echo
echo "=== C. git log -S PWRAP_CAP_RESET ==="
git log --oneline -S 'PWRAP_CAP_RESET' -- drivers/soc/mediatek/mtk-pmic-wrap.c 2>/dev/null | head

echo
echo "=== D. clk-mt6765.c 的 reset 注册（infra rst）==="
grep -n 'mtk_clk_rst_desc\|infra_rst\|reset_num\|reset_node' drivers/clk/mediatek/clk-mt6765.c

echo
echo "=== E. 对照 mt6795.dtsi 的 pwrap resets 写法 ==="
awk '/pwrap@1000d000/{f=1} f{print NR": "$0} f&&/};/{exit}' arch/arm64/boot/dts/mediatek/mt6795.dtsi

echo
echo "=== F. 内核版本 ==="
head -5 Makefile
