#!/bin/bash
# Round 5: final loose ends.
set -u
K=/root/src/ack-6.12
D=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
cd "$K" || exit 1

echo "======== memory/mediatek listing ========"
ls drivers/memory/mediatek/ 2>/dev/null
echo "--- dvfsrc compatibles:"
grep -nE '\.compatible[[:space:]]*=' drivers/memory/mediatek/mtk-dvfsrc.c 2>/dev/null | head
echo "--- emi compatibles:"
grep -rnE '\.compatible[[:space:]]*=' drivers/memory/mediatek/*emi* 2>/dev/null | head

echo
echo "======== devapc / infracfg / socinfo compatibles ========"
grep -nE '\.compatible[[:space:]]*=' drivers/soc/mediatek/mtk-devapc.c | head
grep -nE '\.compatible[[:space:]]*=' drivers/soc/mediatek/mtk-infracfg.c | head
grep -nE '\.compatible[[:space:]]*=' drivers/soc/mediatek/mtk-svs.c | head -5

echo
echo "======== dts: PMIC children (1555-1600) ========"
sed -n '1555,1600p' "$D"

echo
echo "======== dts: does it have these nodes? ========"
for s in mt6765-dvfsrc mt6765-consys mt6765-spmi mt6765-thermal mt6765-smi-common mt6765-smi-larb mt6765-emictrl devapc mt6765-disp mt6765-ufs mt6765-msdc0 mt6765-hdmi; do
	printf '%-24s %s\n' "$s" "$(grep -c "$s" "$D")"
done

echo
echo "======== regulator mt6357 file ========"
ls -la drivers/regulator/mt6357-regulator.c 2>/dev/null
grep -n 'of_match\|platform_driver\|mt6357_regulator' drivers/regulator/mt6357-regulator.c 2>/dev/null | head -8

echo
echo "======== Kconfig entries for the key drivers ========"
for cfg in MMC_MTK I2C_MT65XX SPI_MT65XX PINCTRL_MT6765 COMMON_CLK_MT6765 SERIAL_8250_MT6577 MTK_WDT MTK_PMIC_WRAP MEDIATEK_MT6577_AUXADC MTK_THERMAL MTK_IOMMU MTK_CMD_DISP MTK_SOCINFO MTK_DEVAPC MTK_PM_DOMAINS PMDOMAIN; do
	printf '%-24s %s\n' "$cfg" "$(grep -rhoE "config $cfg\$" --include=Kconfig drivers/ 2>/dev/null | head -1)"
done
