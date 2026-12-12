#!/bin/bash
# 修正两处问题：
#  1) 之前用 `make Image dtbs`，但 Image.gz 不会跟着更新，导致刷进去的其实是旧内核
#     —— T26/T27 的 pstore 从没生效过
#  2) USB_MUSB_MEDIATEK 依赖 NOP_USB_XCEIV，之前没开
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$K" || exit 1
export PATH=/root/tc/neutron/bin:$PATH

echo "=== 打开依赖项 ==="
for opt in NOP_USB_XCEIV USB_MUSB_MEDIATEK USB_ROLE_SWITCH GENERIC_PHY \
           USB_MUSB_HDRC USB_MUSB_DUAL_ROLE USB_GADGET USB_CONFIGFS USB_CONFIGFS_ACM \
           USB_LIBCOMPOSITE USB_F_ACM PHY_MTK_TPHY PSTORE PSTORE_RAM PSTORE_CONSOLE PSTORE_PMSG \
           USB_GADGET_SERIAL; do
  scripts/config --enable "$opt" 2>/dev/null || true
done
make ARCH=arm64 LLVM=1 olddefconfig >/tmp/fix-cfg.log 2>&1
echo "  rc=$?"

echo "=== 校验关键配置 ==="
for o in USB_MUSB_MEDIATEK USB_MUSB_HDRC USB_GADGET USB_CONFIGFS USB_CONFIGFS_ACM \
         NOP_USB_XCEIV PHY_MTK_TPHY PSTORE PSTORE_RAM PSTORE_CONSOLE PSTORE_BLK; do
  v=$(grep -E "^CONFIG_${o}=" .config | head -1)
  printf "  %-24s %s\n" "$o" "${v:-<未设置>}"
done

echo
echo "=== 编译（这次明确要 Image.gz，并删掉旧的强制重压）==="
rm -f arch/arm64/boot/Image.gz
make ARCH=arm64 LLVM=1 -j"$(nproc)" Image.gz dtbs >/tmp/fix-build.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { grep -iE 'error' /tmp/fix-build.log | head -12; exit 1; }

ls -l --time-style=+%H:%M:%S arch/arm64/boot/Image arch/arm64/boot/Image.gz
cp arch/arm64/boot/Image.gz "$OUT/Image-t28.gz"
cp arch/arm64/boot/dts/mediatek/dandelion.dtb "$OUT/dandelion-t28.dtb"
echo
echo "=== 确认新内核里真的有 gadget 和 pstore 符号 ==="
nm vmlinux 2>/dev/null | grep -c -i 'pstore' | sed 's/^/  pstore 符号数: /'
nm vmlinux 2>/dev/null | grep -i 'usb_gadget_probe_driver\|mtk_musb\|f_acm' | head -4
echo "=== 产物 ==="
ls -l "$OUT/Image-t28.gz" "$OUT/dandelion-t28.dtb" "$OUT/initrd-usbgadget.gz"
