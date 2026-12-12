#!/bin/bash
# 读原厂 cust_mt6765_msdc.dtsi（MSDC0/1 pinmux 权威） + 找 dandelion/cust.dtsi + touchscreen
set +e
V=/root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek

echo "=== 1. cust_mt6765_msdc.dtsi 全文 ==="
cat -n $V/cust_mt6765_msdc.dtsi

echo
echo "=== 2. 找 dandelion 目录 / cust.dtsi ==="
find /root/src/dandelion-4.19 -type d -name 'dandelion*' 2>/dev/null
find /root/src/dandelion-4.19 -name 'cust.dtsi' 2>/dev/null | head

echo
echo "=== 3. touchscreen.dtsi 前 40 行 ==="
[ -f $V/touchscreen.dtsi ] && sed -n '1,40p' $V/touchscreen.dtsi
