#!/bin/bash
# 定位 scpsys 驱动 + 确认 apmixedsys 是否注册 ULPOSC1 + pwrap clk 用法
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. 全树搜 mt6765-power-controller ==="
grep -rn 'mt6765-power-controller' --include=*.c --include=*.h . | head -10

echo
echo "=== B. scpsys 类驱动文件在哪 ==="
ls -1 drivers/soc/mediatek/ | head -40

echo
echo "=== C. 全树搜 scpsys of_match（mt6765-scpsys）==="
grep -rn 'mt6765-scpsys\|mt6765_pm_domains\|MT6765_POWER' --include=*.c . | head -10

echo
echo "=== D. apmixedsys 的 clk 表里有没有 ULPOSC ==="
grep -n 'ULPOSC' drivers/clk/mediatek/clk-mt6765.c | head -20

echo
echo "=== E. pwrap clk 实际用法（2460-2560）==="
sed -n '2460,2560p' drivers/soc/mediatek/mtk-pmic-wrap.c

echo
echo "=== F. pwrap_common_init_reg_clock ==="
awk '/static int pwrap_common_init_reg_clock/{f=1} f{print NR": "$0} f&&/^}/{c++; if(c==1) exit}' \
  drivers/soc/mediatek/mtk-pmic-wrap.c

echo
echo "=== G. mt6357 的 irq/mfd 驱动 ==="
grep -rln 'mt6357' drivers/mfd/ drivers/regulator/ drivers/rtc/ 2>/dev/null | head
