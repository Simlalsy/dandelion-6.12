#!/bin/bash
cd /root/src/ack-6.12 || exit 1
export PATH=/root/tc/neutron/bin:$PATH

echo "=== .config 关键项 ==="
grep -E '^CONFIG_(ARM64_(VA_BITS|PA_BITS|4K|16K|64K|PAGES|RANDOMIZE|RELOCATABLE|PTR_AUTH|BTI|MTE|SVE|LSE)|EFI|KASLR|RANDOMIZE)' .config | sort

echo
echo "=== 关键符号 ==="
nm -n vmlinux 2>/dev/null | grep -E ' (_text|_head|primary_entry|__primary_switch|__primary_enter|stext)$'

echo
echo "=== 链接脚本头部 ==="
sed -n '1,40p' arch/arm64/kernel/vmlinux.lds.S
