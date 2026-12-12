#!/bin/bash
# 调查能否让内核通过 USB 输出控制台（这样就不需要用户每次手动进 recovery）
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== 1) MT6765 的 USB 控制器是什么？看 vendor dts ==="
grep -n -A12 'usb20@11200000\|usb@11200000' /root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek/mt6765.dts | head -30

echo
echo "=== 2) 从 stock dtb 反编译结果里找 usb 节点 ==="
grep -n -A14 -iE 'usb20@|usb@11200000|u2phy|tphy' /mnt/e/dandelion-6.12/out/stock-decompiled.dts | head -50

echo
echo "=== 3) 6.12 里 musb-mtk 支持哪些 compatible ==="
grep -n 'of_device_id' -A12 drivers/usb/musb/musb-mtk.c 2>/dev/null | head -20 || echo "(无 musb-mtk.c)"
ls drivers/usb/musb/ | head -20

echo
echo "=== 4) 6.12 里 mtu3 支持哪些 ==="
grep -n -A14 'mtu3_of_match' drivers/usb/mtu3/mtu3_plat.c 2>/dev/null | head -20

echo
echo "=== 5) tphy 支持哪些 ==="
grep -n -A20 'tphy_of_match' drivers/phy/mediatek/phy-mtk-tphy.c 2>/dev/null | head -26

echo
echo "=== 6) g_serial 是否可配 ==="
grep -rn 'config USB_G_SERIAL' drivers/usb/gadget/legacy/Kconfig
grep -rn 'config USB_CONFIGFS_ACM' drivers/usb/gadget/Kconfig 2>/dev/null | head -3
