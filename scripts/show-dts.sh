#!/bin/bash
cd /root/src/ack-6.12/arch/arm64/boot/dts/mediatek || exit 1
echo "########## 头部 1-42 ##########"
sed -n '1,42p' dandelion.dts
echo
echo "########## 尾部 24 行 ##########"
tail -24 dandelion.dts
echo
wc -l dandelion.dts
