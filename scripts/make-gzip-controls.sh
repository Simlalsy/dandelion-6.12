#!/bin/bash
# 用于隔离"打包/gzip 路径"与"内核二进制"的两个对照产物
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/ctrl
mkdir -p "$W"

echo "=== A) 把原厂内核解压后用我们的 gzip 命令重新压缩 ==="
gzip -dc "$OUT/boot-unpack/kernel" > "$W/vendor-Image"
ls -l "$W/vendor-Image"
gzip -n -9 -f -c "$W/vendor-Image" > "$OUT/vendor-regzip.gz"
ls -l "$OUT/vendor-regzip.gz"
echo "  原厂原始 gzip:"
ls -l "$OUT/boot-unpack/kernel"
printf '  原始 gzip 头: '; od -An -tx1 -N4 "$OUT/boot-unpack/kernel"
printf '  重压 gzip 头: '; od -An -tx1 -N4 "$OUT/vendor-regzip.gz"
echo "  两者是否逐字节相同: $(cmp -s "$OUT/boot-unpack/kernel" "$OUT/vendor-regzip.gz" && echo yes || echo no)"

echo
echo "=== B) 我们的内核原始 Image（不压缩）==="
cp /root/src/ack-6.12/arch/arm64/boot/Image "$OUT/Image-raw"
ls -l "$OUT/Image-raw"
