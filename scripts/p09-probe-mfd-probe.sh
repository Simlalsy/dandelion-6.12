#!/bin/bash
# mt6397-core probe：确认 pmic 节点是否必须有 interrupt-controller / 父 irq
set +e
K=/root/src/ack-6.12
cd $K || exit 1

echo "=== A. mt6397-core.c probe 函数 ==="
awk '/^static int mt6397_probe/{f=1} f{print NR": "$0} f&&/^}/{exit}' drivers/mfd/mt6397-core.c

echo
echo "=== B. mt6358_irq_init 调用点 ==="
grep -n 'mt6358_irq_init\|irq_init' drivers/mfd/mt6397-core.c

echo
echo "=== C. mt6358-irq.c 的 of_match / probe 对 parent irq 的要求 ==="
grep -n 'of_match\|compatible\|platform_get_irq\|irq_of_parse' drivers/mfd/mt6358-irq.c | head -20
awk '/int mt6358_irq_init/{f=1} f{print NR": "$0} f&&/^}/{c++; if(c==1) exit}' drivers/mfd/mt6358-irq.c | head -45
