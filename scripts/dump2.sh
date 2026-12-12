#!/bin/bash
# Round 2: the remaining subsystems (pmdomain moved out of soc/ in 6.10+).
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1

show() {
	local f="$1"
	if [ -f "$f" ]; then
		echo "### $f"
		grep -nE '\.compatible[[:space:]]*=|TIMER_OF_DECLARE|IRQCHIP_DECLARE|CLK_OF_DECLARE' "$f" \
			| sed -E 's/^([0-9]+):[[:space:]]*/\1  /' | head -30
		echo
	else
		echo "### $f  <== MISSING"
		echo
	fi
}

echo "======== where did scpsys/pm-domains go ========"
ls drivers/pmdomain/ 2>/dev/null
ls drivers/pmdomain/mediatek/ 2>/dev/null
echo
show drivers/pmdomain/mediatek/mtk-pm-domains.c
show drivers/pmdomain/mediatek/mtk-scpsys.c
show drivers/soc/mediatek/mtk-mmsys.c
show drivers/soc/mediatek/mtk-cmdq-helper.c

echo "======== storage / usb / i2c / spi ========"
show drivers/usb/mtu3/mtu3_plat.c
show drivers/phy/mediatek/phy-mtk-tphy.c
show drivers/i2c/busses/i2c-mt65xx.c
show drivers/spi/spi-mt65xx.c

echo "======== iommu / smi / gce / spmi / efuse ========"
show drivers/iommu/mtk_iommu.c
show drivers/memory/mediatek/mtk-smi.c
show drivers/mailbox/mtk-cmdq-mailbox.c
show drivers/spmi/spmi-mtk-pmif.c
show drivers/nvmem/mtk-efuse.c

echo "======== thermal / keypad / auxadc / adc ========"
ls drivers/thermal/mediatek/ 2>/dev/null
show drivers/thermal/mediatek/auxadc_thermal.c
show drivers/thermal/mediatek/lvts_thermal.c
show drivers/iio/adc/mt6577_auxadc.c
show drivers/input/keyboard/mtk-pmic-keys.c
show drivers/clocksource/timer-mediatek.c
