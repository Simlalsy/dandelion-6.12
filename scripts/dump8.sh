#!/bin/bash
set -u
K=/root/src/ack-6.12
cd "$K" || exit 1
echo "======== irqchip check ========"
ls drivers/irqchip/ | grep -i mtk
echo "--- sysirq decl:"
grep -n 'sysirq\|IRQCHIP_DECLARE' drivers/irqchip/irq-mtk-sysirq.c | tail -8
echo "--- gic-v3 decl:"
grep -n 'IRQCHIP_DECLARE.*gic' drivers/irqchip/irq-gic-v3.c | head -4
echo
echo "======== mtk-smi location + bwc ========"
ls drivers/memory/ | grep -i mtk
grep -n 'smi-bwc\|smi_bwc' drivers/memory/mtk-smi.c | head -5
echo
echo "======== does 6.12 have dvfsrc anywhere? ========"
grep -rl 'dvfsrc' --include=*.c --include=Kconfig drivers/ | head -10
echo
echo "======== 26 exact matches, re-print compact ========"
grep -c . /mnt/e/dandelion-6.12/scripts/raw_compat_c.txt
