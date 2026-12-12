#!/bin/bash
# 从真机反编译 DTS 里抽取 dandelion 需要的硬件事实（只读）
set +e
S=/mnt/e/dandelion-6.12/out/stock-decompiled.dts

echo "=== msdc0 节点（原厂）==="
awk '/msdc@11230000/{f=1} f{print NR": "$0} f&&/^\t};/{exit}' $S | head -80

echo
echo "=== uart0 节点（原厂）==="
awk '/serial@11020000/{f=1} f{print NR": "$0} f&&/^\t};/{exit}' $S | head -30

echo
echo "=== pwrap 节点（原厂）==="
awk '/pwrap@1000d000/{f=1} f{print NR": "$0} f&&/^\t};/{exit}' $S | head -40

echo
echo "=== 原厂 msdc0 pinmux 组名 ==="
grep -nE 'msdc0|msdc_0' $S | head -40

echo
echo "=== 原厂 uart0 pinmux ==="
grep -nE 'urxd|utxd|URXD|UTXD|uart0' $S | head -20
