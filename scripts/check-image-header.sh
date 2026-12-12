#!/bin/bash
# 对比我们的 Image 与原厂 kernel 的 arm64 镜像头，并验证 gzip 完整性
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out

echo "=== 1) 我们的 Image.gz 魔数与解压校验 ==="
xxd -l 8 "$OUT/Image.gz"
echo -n "gzip -t: "; gzip -t "$OUT/Image.gz" && echo OK || echo FAIL
echo "解压后大小: $(gzip -dc "$OUT/Image.gz" | wc -c)   本地 Image: $(stat -c%s "$A/arch/arm64/boot/Image")"

echo
echo "=== 2) arm64 Image header（64 字节头，小端）==="
show_header() {
  local f="$1" name="$2"
  echo "--- $name ---"
  python3 - "$f" <<'PY'
import struct, sys
p = sys.argv[1]
with open(p,'rb') as fh:
    h = fh.read(64)
if len(h) < 64:
    print("  文件过短"); sys.exit()
code0, code1, text_offset, image_size, flags = struct.unpack('<IIQQQ', h[:32])
magic = h[56:60].decode('ascii', 'replace')
print(f"  code0 (branch)   = 0x{code0:08x}")
print(f"  code1            = 0x{code1:08x}")
print(f"  text_offset      = 0x{text_offset:x}")
print(f"  image_size       = 0x{image_size:x} ({image_size/1024/1024:.2f} MiB)")
print(f"  flags            = 0x{flags:x}  (bit0={flags&1} page_size, bits1-2={((flags>>1)&3)} endianness, bits3-5={((flags>>3)&7)} pa_bits)")
print(f"  magic            = '{magic}'")
print(f"  pe header off    = 0x{struct.unpack('<I', h[60:64])[0]:x}")
PY
}
show_header "$A/arch/arm64/boot/Image" "我们的 Image"
show_header /tmp/stock-kernel-decompressed "原厂 kernel 解压后" 2>/dev/null || true

echo
echo "=== 3) 解压原厂 kernel 供对比 ==="
if [ -f "$OUT/boot-unpack/kernel" ]; then
  file "$OUT/boot-unpack/kernel"
  xxd -l 8 "$OUT/boot-unpack/kernel"
  gzip -dc "$OUT/boot-unpack/kernel" > /tmp/stock-kernel-decompressed 2>/dev/null && \
    echo "解压成功: $(stat -c%s /tmp/stock-kernel-decompressed) 字节" || echo "解压失败"
  [ -s /tmp/stock-kernel-decompressed ] && show_header /tmp/stock-kernel-decompressed "原厂 Image"
fi

echo
echo "=== 4) 关键配置核对 ==="
cd "$A" || exit 1
for k in CONFIG_SERIAL_EARLYCON CONFIG_SERIAL_8250_CONSOLE CONFIG_SERIAL_8250_MT6577 \
         CONFIG_ARM64_VA_BITS CONFIG_ARM64_VA_BITS_39 CONFIG_ARM64_VA_BITS_48 \
         CONFIG_ARM64_4K_PAGES CONFIG_ARM64_PA_BITS_40 CONFIG_RELOCATABLE \
         CONFIG_KERNEL_GZIP CONFIG_CMDLINE CONFIG_CMDLINE_FORCE; do
  printf '  %-30s %s\n' "$k" "$(grep -E "^(# )?${k}[= ]" .config 2>/dev/null | head -2 | tr '\n' ' ')"
done
