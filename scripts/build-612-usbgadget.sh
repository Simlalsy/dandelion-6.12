#!/bin/bash
# 路线 A：让 6.12 通过 USB gadget 暴露一个串口控制台，不需要 UART，不需要用户态根文件系统
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$K" || exit 1
export PATH=/root/tc/neutron/bin:$PATH

echo "=== 1) dandelion.dts 打开 USB 与 PHY ==="
DTS=arch/arm64/boot/dts/mediatek/dandelion.dts
python3 - "$DTS" <<'PY'
import sys, io
p = sys.argv[1]
s = io.open(p, encoding='utf-8').read()
if '&usb2' in s:
    print("  已经有了，跳过"); sys.exit(0)
add = """
&usb2 {
	status = "okay";
};

&u2phy {
	status = "okay";
};

&u2port {
	status = "okay";
};
"""
# 追加到文件末尾
io.open(p, 'w', encoding='utf-8').write(s.rstrip('\n') + '\n' + add)
print("  已追加 &usb2 / &u2phy / &u2port 的 status=okay")
PY

echo
echo "=== 2) 打开 USB gadget 与 MUSB 配置 ==="
for opt in USB USB_GADGET USB_MUSB_HDRC USB_MUSB_MEDIATEK USB_LIBCOMPOSITE \
           USB_CONFIGFS USB_CONFIGFS_ACM PHY_MTK_TPHY USB_SUPPORT; do
  scripts/config --enable "$opt" 2>/dev/null || true
done
make ARCH=arm64 LLVM=1 olddefconfig >/tmp/usb-cfg.log 2>&1
echo "  rc=$?"
grep -E '^CONFIG_(USB|USB_GADGET|USB_MUSB|USB_CONFIGFS|USB_LIBCOMPOSITE|PHY_MTK_TPHY)' .config | sort

echo
echo "=== 3) 编译 Image + dtbs ==="
make ARCH=arm64 LLVM=1 -j"$(nproc)" Image dtbs >/tmp/usb-build.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { grep -iE 'error' /tmp/usb-build.log | head -10; exit 1; }
cp arch/arm64/boot/Image.gz "$OUT/Image-usbgadget.gz"
cp arch/arm64/boot/dts/mediatek/dandelion.dtb "$OUT/dandelion-usb.dtb"
ls -l "$OUT/Image-usbgadget.gz" "$OUT/dandelion-usb.dtb"

echo
echo "=== 4) 做极简 initramfs ==="
apt-get install -y --no-install-recommends busybox-static >/tmp/bb.log 2>&1
BB=$(command -v busybox || echo /bin/busybox)
echo "  busybox: $BB"
R=/tmp/initrd
rm -rf "$R"; mkdir -p "$R"/{bin,sbin,proc,sys,dev,tmp}
cp "$BB" "$R/bin/busybox"
for a in sh mount mkdir ln ls cat echo sleep dmesg; do ln -sf busybox "$R/bin/$a"; done
cat > "$R/init" <<'INIT'
#!/bin/busybox sh
/bin/busybox --install -s /bin
mount -t proc none /proc
mount -t sysfs none /sys
mount -t devtmpfs none /dev 2>/dev/null
mkdir -p /dev/pts; mount -t devpts none /dev/pts 2>/dev/null
mount -t configfs none /sys/kernel/config 2>/dev/null
G=/sys/kernel/config/usb_gadget/g1
mkdir -p $G
echo 0x1d6b > $G/idVendor
echo 0x0104 > $G/idProduct
mkdir -p $G/strings/0x409
echo "dandelion612" > $G/strings/0x409/serialnumber
echo "dandelion" > $G/strings/0x409/manufacturer
echo "6.12 console" > $G/strings/0x409/product
mkdir -p $G/configs/c.1/strings/0x409
echo "acm" > $G/configs/c.1/strings/0x409/configuration
mkdir -p $G/functions/acm.usb0
ln -sf $G/functions/acm.usb0 $G/configs/c.1/ 2>/dev/null
UDC=$(ls /sys/class/udc 2>/dev/null | head -1)
echo "UDC=$UDC"
[ -n "$UDC" ] && echo "$UDC" > $G/UDC
echo "=== dandelion 6.12 gadget up, UDC=$UDC ==="
exec setsid cttyhack /bin/sh
INIT
chmod +x "$R/init"
chmod +x "$R/bin/busybox"
( cd "$R" && find . | cpio -o -H newc 2>/dev/null | gzip -9 > "$OUT/initrd-usbgadget.gz" )
ls -l "$OUT/initrd-usbgadget.gz"
