#!/bin/bash
# 探测 6.12 树里各驱动对 mt6765 的支持情况（只读）
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== 1. pwrap: struct 里的 clock 字段 ==="
grep -n 'clk' drivers/soc/mediatek/mtk-pmic-wrap.c | head -30

echo
echo "=== 2. pwrap_mt6765 结构体全文 ==="
sed -n '2270,2300p' drivers/soc/mediatek/mtk-pmic-wrap.c

echo
echo "=== 3. mtk_wdt compatible 列表 ==="
grep -n 'compatible = "mediatek' drivers/watchdog/mtk_wdt.c

echo
echo "=== 4. scpsys / pm-domains 对 mt6765 的支持 ==="
grep -rn 'mt6765-power-controller' drivers/soc/mediatek/ | head

echo
echo "=== 5. mtk-sd compatible 全表 ==="
grep -n 'compatible = "mediatek' drivers/mmc/host/mtk-sd.c

echo
echo "=== 6. 8250_mtk compatible 全表 ==="
grep -n 'compatible = "mediatek' drivers/tty/serial/8250/8250_mtk.c

echo
echo "=== 7. mt6357.dtsi 顶层标签与关键 regulator ==="
grep -nE 'mt6357_(pmic|vemc|vio18|vmch|vmc|vproc|vsram_proc|vdram|vibr|vaud|vsim|vcore)[a-z0-9_]*:' \
  arch/arm64/boot/dts/mediatek/mt6357.dtsi

echo
echo "=== 8. mt6357.dtsi 头部 include / 标签名 ==="
sed -n '1,40p' arch/arm64/boot/dts/mediatek/mt6357.dtsi

echo
echo "=== 9. clk-mt6765.c 提供的 clock provider compatible ==="
grep -n 'compatible = "mediatek' drivers/clk/mediatek/clk-mt6765.c

echo
echo "=== 10. pinctrl-th 的 MTK_PUPD / bias 宏支持 ==="
grep -n 'MTK_PUPD_SET_R1R0' drivers/pinctrl/mediatek/pinctrl-paris.c | head

echo
echo "=== 11. mt6765-pinfunc.h 里 msdc0/uart0 相关 pinmux 名 ==="
grep -nE 'GPIO(95|96)__FUNC_(URXD0|UTXD0)|GPIO(122|123|124|125|126|127|128|129|130|131|132|133)__FUNC' \
  /root/src/ack-6.12/include/dt-bindings/pinctrl/mediatek,mt6765-pinfunc.h | head -40
