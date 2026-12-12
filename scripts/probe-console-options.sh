#!/bin/bash
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== musb/mediatek.c 需要的 DT 属性 ==="
sed -n '1,80p' drivers/usb/musb/mediatek.c | grep -nE 'of_|platform_get|devm_|property' | head -20
echo "--- probe 关键行 ---"
grep -n -E 'of_property|platform_get_irq|devm_clk|devm_phy|of_platform|glue->|"phys"|dr_mode' drivers/usb/musb/mediatek.c | head -30

echo
echo "=== tphy 的 of_match 名称 ==="
grep -n -E 'of_device_id|compatible' drivers/phy/mediatek/phy-mtk-tphy.c | head -20

echo
echo "=== 6.12 是否有 simple-framebuffer / simpledrm 支持 ==="
grep -rn 'simple-framebuffer' drivers/gpu/drm/tiny/simpledrm.c 2>/dev/null | head -5
grep -n 'config DRM_SIMPLEDRM' -A6 drivers/gpu/drm/tiny/Kconfig
grep -n 'config FRAMEBUFFER_CONSOLE' -A5 drivers/video/console/Kconfig

echo
echo "=== stock dtb 里有没有 framebuffer 节点 ==="
grep -n -i -A8 'simple-framebuffer\|framebuffer@' /mnt/e/dandelion-6.12/out/stock-decompiled.dts | head -30

echo
echo "=== pstore/blk 是否可用 ==="
grep -n 'config PSTORE_BLK' -A8 fs/pstore/Kconfig 2>/dev/null | head -12
