#!/bin/bash
# 从 anvil 参考材料里提取 msdc0 的真实 pinmux 写法
set +e
R=/mnt/e/dandelion-6.12/refs/anvil

echo "=== 1. cust_mt6765_msdc.dtsi（anvil 版）里的 pinmux ==="
grep -n 'pinmux\|msdc0_pins\|PINMUX_GPIO' $R/cust_mt6765_msdc.dtsi | head -60

echo
echo "=== 2. anvil.dts 里 msdc0 节点 ==="
awk '/&mmc0|&msdc0/{f=1} f{print NR": "$0} f&&/^};/{exit}' $R/anvil.dts | head -60

echo
echo "=== 3. anvil.dts 里所有 MSDC0 pinmux 定义 ==="
grep -n 'MSDC0_DAT\|MSDC0_CLK\|MSDC0_CMD\|MSDC0_DSL\|MSDC0_RSTB' $R/anvil.dts | head -40

echo
echo "=== 4. anvil.dts 里 uart0 pinmux ==="
grep -n 'URXD0\|UTXD0\|uart0' $R/anvil.dts | head -20

echo
echo "=== 5. mt6765.dts（anvil 5.10 SoC）里 msdc0 节点定义 ==="
awk '/mmc0: mmc@11230000|msdc0: msdc@11230000/{f=1} f{print NR": "$0} f&&/^\t\t};/{exit}' $R/mt6765.dts | head -30
