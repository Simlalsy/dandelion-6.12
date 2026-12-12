#!/bin/bash
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1
echo "=== musb/mediatek.c 支持的 compatible ==="
grep -n -A14 'of_device_id\|musb_mtk_id' drivers/usb/musb/mediatek.c 2>/dev/null | head -25
echo
echo "=== musb Kconfig 里的 MEDIATEK 项 ==="
grep -n -A10 'config USB_MUSB_MEDIATEK' drivers/usb/musb/Kconfig | head -16
echo
echo "=== 6.12 是否有 musb-mtk 需要的 mtk-musb glue ==="
ls drivers/usb/musb/ | grep -i med
echo
echo "=== phy-mtk-tphy 支持列表 ==="
grep -n -A22 'mtk_tphy_of_match\|tphy_of_match' drivers/phy/mediatek/phy-mtk-tphy.c 2>/dev/null | head -28
echo
echo "=== vendor 4.19 的 usb0@11200000 完整节点 ==="
sed -n '1978,2010p' /root/src/dandelion-4.19/arch/arm64/boot/dts/mediatek/mt6765.dts
