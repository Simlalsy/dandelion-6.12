#!/bin/bash
set -u
V=/root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek
echo "=== vendor mt6765.dts 里所有 usb 相关行 ==="
grep -n -i 'usb\|tphy\|u2phy\|musb\|mtu3' "$V/mt6765.dts" | head -40
echo
echo "=== stock 反编译 dts 里 usb 相关 ==="
grep -n -i 'usb\|tphy\|u2phy\|musb\|mtu3' /mnt/e/dandelion-6.12/out/stock-decompiled.dts | head -40
