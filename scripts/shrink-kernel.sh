#!/bin/bash
# 验证"内核太大导致 LK 解压越界"假设：把 Image 压到 30 MB 以下
# 做法：关掉 arm64 defconfig 里一大批与手机无关的驱动（网卡/SCSI/DRM/声卡/媒体/USB 主机等）
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 当前大小（改前）==="
ls -l arch/arm64/boot/Image 2>/dev/null | awk '{printf "  Image %.2f MB\n", $5/1048576}'

echo
echo "=== 关闭与 bring-up 无关的大块子系统 ==="
# 注意：这些都是"手机 bring-up 完全不需要"的
for k in \
  SCSI ATA PATA_SCH SATA_AHCI \
  INFINIBAND ISDN \
  DRM SOUND SND MEDIA_SUPPORT \
  USB_SUPPORT USB_EHCI_HCD USB_OHCI_HCD USB_XHCI_HCD \
  WLAN WIRELESS LAN_VENDOR_AMD NET_VENDOR_INTEL NET_VENDOR_REALTEK \
  NET_VENDOR_BROADCOM NET_VENDOR_MARVELL NET_VENDOR_MELLANOX \
  NET_VENDOR_MICROSOFT NET_VENDOR_NVIDIA NET_VENDOR_QLOGIC \
  NET_VENDOR_BROCADE NET_VENDOR_CHELSIO NET_VENDOR_CISCO \
  NET_VENDOR_DEC NET_VENDOR_DLINK NET_VENDOR_EMULEX \
  NET_VENDOR_EXAR NET_VENDOR_FUJITSU NET_VENDOR_HP \
  NET_VENDOR_IBM NET_VENDOR_I825XX NET_VENDOR_MICREL \
  NET_VENDOR_MYRI NET_VENDOR_NATSEMI NET_VENDOR_NETERION \
  NET_VENDOR_NETRONOME NET_VENDOR_PACKET_ENGINES \
  NET_VENDOR_SAMSUNG NET_VENDOR_SEEQ NET_VENDOR_SILAN \
  NET_VENDOR_SIS NET_VENDOR_SMSC NET_VENDOR_SUN NET_VENDOR_TEHUTI \
  NET_VENDOR_TI NET_VENDOR_TOSHIBA NET_VENDOR_VIA NET_VENDOR_WIZNET \
  NET_VENDOR_XILINX NET_VENDOR_XSCALE NET_VENDOR_3COM \
  NET_VENDOR_ADAPTEC NET_VENDOR_AGERE NET_VENDOR_ALTEON \
  NET_VENDOR_AMAZON NET_VENDOR_AMD NET_VENDOR_AQUANTIA \
  NET_VENDOR_ARC NET_VENDOR_ATHEROS NET_VENDOR_BROADCOM2 \
  PCMCIA HAMRADIO DVB_CORE \
  FUSION MPT3SAS MEGARAID_SAS \
  XFS BTRFS GFS2 OCFS2 NILFS2 REISERFS JFS \
  NFSD NFS_FS CIFS CEPH \
  VFIO KVM \
  PCI_MSI PCIEPORTBUS PCIEASPM PCI_STUB \
  GREY_BUS SLIMBUS \
  INPUT_MOUSEDEV INPUT_JOYDEV INPUT_TABLET \
  HID_GENERIC HID_LOGITECH HID_ELAN HID_MICROSOFT HID_WACOM \
  WATCHDOG_NOWAYOUT \
  FTRACE_SYSCALLS STACK_TRACER \
  DEBUG_INFO DEBUG_INFO_BTF GDB_SCRIPTS \
  ; do
  scripts/config --file .config --disable "$k" 2>/dev/null
done

# 优化尺寸
scripts/config --file .config --enable CC_OPTIMIZE_FOR_SIZE
scripts/config --file .config --disable CC_OPTIMIZE_FOR_PERFORMANCE

make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1

echo
echo "=== 编译 ==="
make ARCH=arm64 LLVM=1 -j16 Image Image.gz >/tmp/build-small.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -25 /tmp/build-small.log; exit 1; }

echo
echo "=== 大小对比 ==="
SZ=$(stat -c%s arch/arm64/boot/Image)
CZ=$(stat -c%s arch/arm64/boot/Image.gz)
printf '  我们的 Image     %.2f MB（解压）  / %.2f MB（压缩）\n' "$(echo "scale=4;$SZ/1048576"|bc)" "$(echo "scale=4;$CZ/1048576"|bc)"
echo "  原厂 Image       30.34 MB（解压）  / 11.53 MB（压缩）"
if [ "$SZ" -lt 31457280 ]; then echo "  ✅ 已小于原厂（30 MB），可以验证假设"; else echo "  ⚠ 仍偏大，需继续裁剪"; fi

cp arch/arm64/boot/Image.gz "$OUT/Image-small.gz"
cp arch/arm64/boot/Image "$OUT/Image-small"
echo "  → $OUT/Image-small.gz"
