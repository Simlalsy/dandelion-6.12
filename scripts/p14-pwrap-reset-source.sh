#!/bin/bash
# 判定 pwrap 在 mt6765 上的 reset 该从哪来：infracfg 是否提供 PMIC_WRAP reset
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. mt6765-resets.h 全文中所有 PMIC / WRAP 相关 ==="
grep -n 'PMIC\|WRAP\|PWRAP' include/dt-bindings/reset/mediatek,mt6765-resets.h

echo
echo "=== B. mt6765-resets.h 的 INFRA 段（前 70 行）==="
sed -n '1,70p' include/dt-bindings/reset/mediatek,mt6765-resets.h

echo
echo "=== C. clk-mt6765.c 是否把 infracfg 注册成 reset controller ==="
grep -n 'reset_num\|mt6765_infra_rst\|rst' drivers/clk/mediatek/clk-mt6765.c | head -20

echo
echo "=== D. git log: pwrap 驱动最近有没有被改过 ==="
git -C $K log --oneline -8 -- drivers/soc/mediatek/mtk-pmic-wrap.c 2>/dev/null
echo '--- dtsi ---'
git -C $K log --oneline -5 -- arch/arm64/boot/dts/mediatek/mt6765.dtsi 2>/dev/null
echo '--- status ---'
git -C $K status --short 2>/dev/null | head -20

echo
echo "=== E. HAS_CAP / PWRAP_CAP_RESET 定义 ==="
grep -n '#define PWRAP_CAP_\|#define HAS_CAP' drivers/soc/mediatek/mtk-pmic-wrap.c
