#!/bin/bash
K=/root/src/ack-6.12
cd "$K" || exit 1
echo "=== mt6765.dtsi 里的 USB 节点 ==="
grep -n -i -E 'usb|musb|mtu3|u2phy|phy' arch/arm64/boot/dts/mediatek/mt6765.dtsi | head -25
echo
echo "=== dandelion.dts 里有没有 usb ==="
grep -n -i -E 'usb|musb' arch/arm64/boot/dts/mediatek/dandelion.dts || echo "  没有"
echo
echo "=== 当前 USB gadget / musb 配置 ==="
grep -E '^CONFIG_(USB_(GADGET|MUSB|CONFIGFS|DWC3|MTU3)|USB_GADGET_)' .config | sort
echo "--- 未设置的 ---"
grep -E '^# CONFIG_(USB_MUSB|USB_GADGET|USB_CONFIGFS|USB_MTU3)' .config | head -15
echo
echo "=== mt6765 的 musb 驱动是否存在 ==="
ls drivers/usb/musb/ 2>/dev/null | grep -i -E 'mtu|mediatek|mt67' || echo "  musb 目录里没有 mediatek 驱动"
ls drivers/usb/mtu3/ 2>/dev/null | head
