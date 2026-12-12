#!/bin/bash
cd /root/src/ack-6.12 || exit 1
export PATH=/root/tc/neutron/bin:$PATH

echo "=== vmlinux 最前面的 12 个符号 ==="
nm -n vmlinux 2>/dev/null | head -12

echo
echo "=== Image / Image.gz 大小 ==="
ls -l arch/arm64/boot/Image arch/arm64/boot/Image.gz 2>&1

echo
echo "=== vmlinux.lds.S 里 .head.text 的位置 ==="
grep -n -B2 -A12 'KIMAGE_VADDR' arch/arm64/kernel/vmlinux.lds.S | head -40
