#!/bin/bash
# 对比我们的 Image 与原厂 kernel 的前 256 字节，看入口指令
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out

echo "=== 我们的 Image 前 256 字节 ==="
xxd -l 256 "$A/arch/arm64/boot/Image"

echo
echo "=== 原厂 Image 前 256 字节 ==="
xxd -l 256 /tmp/stock-kernel-decompressed

echo
echo "=== 反汇编前两条指令（用 llvm-objdump 或 objdump）==="
dis_first() {
  local f="$1" name="$2"
  echo "--- $name ---"
  dd if="$f" of=/tmp/head.bin bs=1 count=64 2>/dev/null
  if command -v llvm-objdump >/dev/null 2>&1; then
    llvm-objdump -D -b binary -m aarch64 --start-address=0 --stop-address=16 /tmp/head.bin 2>/dev/null | tail -5
  else
    objdump -D -b binary -m aarch64 --start-address=0 --stop-address=16 /tmp/head.bin 2>/dev/null | tail -5
  fi
}
dis_first "$A/arch/arm64/boot/Image" "我们的"
dis_first /tmp/stock-kernel-decompressed "原厂"

echo
echo "=== 我们内核的 EFI 相关配置 ==="
cd "$A" || exit 1
grep -E 'CONFIG_EFI|CONFIG_EFI_STUB|CONFIG_EFI_ZBOOT|CONFIG_EFI_ARMSTUB' .config || echo "(无 EFI 配置)"
