#!/bin/bash
# 查 scpsys / power domain / ulposc / mt6357 pmic 细节，以及 mtk-sd 的 mt6765 实测
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. drivers/soc/mediatek 里所有 6765 出现 ==="
grep -rn '6765' drivers/soc/mediatek/ | head -20

echo
echo "=== B. mtk-scpsys / mtk-pm-domains 的 of_match 全表 ==="
for f in drivers/soc/mediatek/mtk-scpsys.c drivers/soc/mediatek/mtk-pm-domains.c; do
  echo "--- $f ---"
  [ -f "$f" ] && grep -n 'compatible = "mediatek' "$f"
done

echo
echo "=== C. mtk-sd.c 里 mt6765 全部出现（含 mt6765_compat 定义）==="
grep -n 'mt6765' drivers/mmc/host/mtk-sd.c

echo
echo "=== D. mt6765_compat 结构体内容 ==="
awk '/static const struct mtk_mmc_compatible mt6765_compat/{f=1} f{print NR": "$0} f&&/^};/{exit}' \
  drivers/mmc/host/mtk-sd.c

echo
echo "=== E. mt6765-clk.h 里有没有 ULPO ==="
grep -n 'ULPO\|ULPOSC' include/dt-bindings/clock/mt6765-clk.h

echo
echo "=== F. CLK_IFR_PMIC_AP / CLK_TOP_CLK26M 确认 ==="
grep -n 'CLK_IFR_PMIC_AP\|CLK_TOP_CLK26M\b' include/dt-bindings/clock/mt6765-clk.h

echo
echo "=== G. mt6357.dtsi 是否自带 interrupt-controller / 需要父级 ==="
grep -n 'interrupt' arch/arm64/boot/dts/mediatek/mt6357.dtsi | head -20

echo
echo "=== H. mt6357.dtsi 行数与 &pwrap 引用 ==="
grep -n '&pwrap\|&pio\|status' arch/arm64/boot/dts/mediatek/mt6357.dtsi | head
wc -l arch/arm64/boot/dts/mediatek/mt6357.dtsi
