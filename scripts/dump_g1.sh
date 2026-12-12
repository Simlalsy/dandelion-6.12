#!/bin/bash
# Dump the compatible lists of the drivers that matter for a boot (G1 set)
# and for the major peripherals, so family support can be judged.
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1

show() {
	local f="$1"
	if [ -f "$f" ]; then
		echo "### $f"
		grep -nE '\.compatible[[:space:]]*=|compatible[[:space:]]*=' "$f" \
			| sed -E 's/^([0-9]+):[[:space:]]*/\1  /' | head -40
		echo
	else
		echo "### $f  <== MISSING"
		echo
	fi
}

echo "======== G1 boot-critical ========"
show drivers/tty/serial/8250/8250_mtk.c
show drivers/clocksource/timer-mediatek.c
show drivers/irqchip/irq-gic-v3.c
show drivers/irqchip/irq-mtk-sysirq.c
show drivers/irqchip/irq-mtk-cirq.c
show drivers/soc/mediatek/mtk-pmic-wrap.c
show drivers/mfd/mt6397-core.c
show drivers/regulator/mt6357-regulator.c
show drivers/rtc/rtc-mt6397.c
show drivers/watchdog/mtk_wdt.c
show drivers/mmc/host/mtk-sd.c

echo "======== power / pinctrl / gpio ========"
show drivers/soc/mediatek/mtk-scpsys.c
show drivers/soc/mediatek/mtk-pm-domains.c
show drivers/pinctrl/mediatek/mtk-eint.c
show drivers/pinctrl/mediatek/pinctrl-mt6765.c
