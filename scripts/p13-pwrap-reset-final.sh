#!/bin/bash
# 关键判定：pwrap_mt6765 的 caps 到底有没有 PWRAP_CAP_RESET；devm_reset_control_get 是否 optional
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. 精确取 pwrap_mt6765 结构体（从 static 行到下一个 }; ）==="
awk '/static const struct pmic_wrapper_type pwrap_mt6765 = \{/{f=1} f{print NR": "$0} f&&/^\};/{exit}' \
  drivers/soc/mediatek/mtk-pmic-wrap.c

echo
echo "=== B. include/linux/reset.h 里 devm_reset_control_get 系列 ==="
grep -n 'devm_reset_control_get' include/linux/reset.h

echo
echo "=== C. __devm_reset_control_get 实现 ==="
sed -n '1225,1265p' drivers/reset/core.c

echo
echo "=== D. 有没有其它板的 pwrap 带 resets 属性（全 dts 搜 reset-names = \"pwrap\"）==="
grep -rn 'reset-names = "pwrap"' arch/arm64/boot/dts/ | head

echo
echo "=== E. mtk_wdt 的 reset id 定义（TOPRGU）==="
grep -rn 'MTK_TOPRGU_PMIC\|PMIC_WRAP_RST\|MT6765_TOPRGU_RST_NUM' drivers/watchdog/mtk_wdt.c include/dt-bindings/reset/ 2>/dev/null | head

echo
echo "=== F. mt6765-resets.h 里 TOPRGU 相关 ==="
grep -n 'TOPRGU' include/dt-bindings/reset/mediatek,mt6765-resets.h | head -30
