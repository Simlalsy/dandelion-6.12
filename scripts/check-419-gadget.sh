#!/bin/bash
K=/root/src/blossom-4.19-universal
cd "$K" || exit 1
CFG=out-n24/.config
echo "=== 4.19 树的 USB gadget 配置 ($CFG) ==="
grep -E '^CONFIG_(USB_GADGET|USB_CONFIGFS|USB_CONFIGFS_ACM|USB_F_ACM|USB_MUSB|USB_MUSB_MEDIATEK|NOP_USB_XCEIV|USB_LIBCOMPOSITE)' "$CFG" 2>/dev/null | sort
echo "--- 未设置的 ---"
grep -E '^# CONFIG_(USB_CONFIGFS|USB_GADGET|USB_MUSB)' "$CFG" 2>/dev/null | head
echo
echo "=== 对照：官方 4.19 内核里有没有 f_acm 符号 ==="
OFF=/mnt/e/dandelion-6.12/out/official-unpack/kernel
gzip -dc "$OFF" > /tmp/off.img 2>/dev/null
strings -n 6 /tmp/off.img | grep -m6 -E 'usb_f_acm|acm_ms|g_serial|ttyGS0' || echo "  没有找到 acm 相关字符串"
echo
echo "=== 官方内核里有没有 mtk musb / configfs ==="
strings -n 6 /tmp/off.img | grep -m6 -E 'mtk-musb|usb_configfs|configfs' || echo "  没找到"
