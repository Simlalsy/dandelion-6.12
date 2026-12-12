#!/bin/bash
# VA_BITS 改完后全量重建
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 追加：首启期关掉 KASLR，减少一个变量 ==="
scripts/config --file .config --disable RANDOMIZE_BASE
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
printf '  CONFIG_RANDOMIZE_BASE  %s\n' "$(grep -E '^CONFIG_RANDOMIZE_BASE' .config || echo 'not set')"
printf '  CONFIG_ARM64_VA_BITS   %s\n' "$(grep -E '^CONFIG_ARM64_VA_BITS=' .config)"
cp .config arch/arm64/configs/dandelion_defconfig

echo
echo "=== 串行引导主机工具 ==="
make ARCH=arm64 LLVM=1 -j1 prepare scripts >/tmp/boot2.log 2>&1; echo "  rc=$?"

echo
echo "=== 全量重建（VA_BITS 变了，必须重建全部）==="
START=$(date +%s)
make ARCH=arm64 LLVM=1 -j16 Image Image.gz dtbs >/tmp/build-vabits.log 2>&1
RC=$?
END=$(date +%s)
echo "  rc=$RC  耗时 $((END-START)) 秒"

if [ $RC -ne 0 ]; then
  echo "=== 失败，最后 30 行 ==="; tail -30 /tmp/build-vabits.log; exit 1
fi

echo
echo "=== 产物 ==="
ls -lh arch/arm64/boot/Image arch/arm64/boot/Image.gz arch/arm64/boot/dts/mediatek/dandelion.dtb

echo
echo "=== 校验新的 arm64 镜像头 ==="
python3 - arch/arm64/boot/Image <<'PY'
import struct, sys
with open(sys.argv[1],'rb') as fh: h = fh.read(64)
_, _, text_offset, image_size, flags = struct.unpack('<IIQQQ', h[:32])
print(f"  text_offset = 0x{text_offset:x}")
print(f"  image_size  = 0x{image_size:x} ({image_size/1024/1024:.2f} MiB)")
print(f"  flags       = 0x{flags:x}   (pa_bits 字段 bits3-5 = {((flags>>3)&7)})")
print(f"  magic       = '{h[56:60].decode()}'")
PY

echo
echo "=== 拷贝到 out ==="
cp arch/arm64/boot/Image.gz "$OUT/Image.gz"
cp arch/arm64/boot/Image "$OUT/Image"
cp arch/arm64/boot/dts/mediatek/dandelion.dtb "$OUT/dandelion.dtb"
echo "  error: $(grep -c 'Error' /tmp/build-vabits.log || true)   warning: $(grep -c 'warning:' /tmp/build-vabits.log || true)"
