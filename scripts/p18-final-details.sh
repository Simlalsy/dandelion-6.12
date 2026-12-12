#!/bin/bash
# 写 dts 前最后一批细节：cpu 节点默认状态、earlycon 名字、mmsys compatible、msdc1
set +e
K=/root/src/ack-6.12
cd $K || exit 1
D=arch/arm64/boot/dts/mediatek

echo "=== A. cpu0 / cpu4 节点（80-100, 156-180）==="
sed -n '80,100p' $D/mt6765.dtsi
echo '...'
sed -n '156,180p' $D/mt6765.dtsi

echo
echo "=== B. cpu4-7 有没有 status=disabled ==="
sed -n '156,232p' $D/mt6765.dtsi | grep -n 'status\|cpu@\|compatible\|reg ='

echo
echo "=== C. earlycon: 8250_mtk 注册的名字 ==="
grep -n 'EARLYCON_DECLARE\|OF_EARLYCON_DECLARE\|early_console_setup' drivers/tty/serial/8250/8250_mtk.c

echo
echo "=== D. mmsys / smi 等节点 compatible（确认非必需）==="
grep -n -A3 'mmsys: clock-controller@14000000' $D/mt6765.dtsi

echo
echo "=== E. mmc0 现在的 reg/clocks（确认第二段 reg 存在）==="
sed -n '1151,1165p' $D/mt6765.dtsi

echo
echo "=== F. mt6357.dtsi 与 HEAD 的差异（别人改了什么）==="
git diff --stat $D/mt6357.dtsi
git diff $D/mt6357.dtsi | head -40

echo
echo "=== G. Makefile 里 mediatek 段现状 ==="
grep -n 'mt6765-nokia-roo\|mt6765.dtb' $D/Makefile
