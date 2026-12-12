#!/bin/bash
K=/root/src/ack-6.12
cd "$K" || exit 1
echo "=== 文件修改时间 ==="
ls -l --time-style=+%H:%M:%S vmlinux arch/arm64/boot/Image arch/arm64/boot/Image.gz .config 2>&1
echo
echo "=== .config 里现在 USB_MUSB_MEDIATEK / PSTORE 是什么状态 ==="
grep -E 'USB_MUSB_MEDIATEK|^CONFIG_PSTORE=|^CONFIG_PSTORE_BLK=' .config
echo
echo "=== USB_MUSB_MEDIATEK 的 Kconfig 依赖 ==="
grep -n -B6 'config USB_MUSB_MEDIATEK' drivers/usb/musb/Kconfig
grep -n -A8 'config USB_MUSB_MEDIATEK' drivers/usb/musb/Kconfig
echo
echo "=== 编译产物里有没有 mediatek musb 符号 ==="
nm vmlinux 2>/dev/null | grep -i 'musb' | head -8
