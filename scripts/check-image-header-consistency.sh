#!/bin/bash
# 检查我们内核头部的 image_size 与实际大小是否一致（LK 可能按它做校验）
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1

echo "=== 我们的 Image ==="
python3 - <<'PY'
import struct, os
p = "/root/src/ack-6.12/arch/arm64/boot/Image"
sz = os.path.getsize(p)
h = open(p, "rb").read(64)
code0, code1, toff, isz, flags = struct.unpack("<IIQQQ", h[:32])
magic = h[56:60]
print(f"  文件实际大小 : {sz} (0x{sz:x})  = {sz/1048576:.2f} MB")
print(f"  code0        : 0x{code0:08x}")
print(f"  code1        : 0x{code1:08x}")
print(f"  text_offset  : 0x{toff:x}")
print(f"  image_size   : {isz} (0x{isz:x})  = {isz/1048576:.2f} MB")
print(f"  flags        : 0x{flags:x}")
print(f"  magic        : {magic!r}")
print(f"  image_size == 实际大小 ? {isz == sz}")
PY

echo
echo "=== 原厂内核（能启动）对比 ==="
python3 - <<'PY'
import struct, os, gzip
p = "/mnt/e/dandelion-6.12/out/boot-unpack/kernel"
try:
    raw = gzip.decompress(open(p, "rb").read())
except Exception as e:
    print("  解压失败", e)
    raise SystemExit
sz = len(raw)
h = raw[:64]
code0, code1, toff, isz, flags = struct.unpack("<IIQQQ", h[:32])
magic = h[56:60]
print(f"  解压后大小   : {sz} (0x{sz:x})  = {sz/1048576:.2f} MB")
print(f"  code0        : 0x{code0:08x}")
print(f"  code1        : 0x{code1:08x}")
print(f"  image_size   : {isz} (0x{isz:x})  = {isz/1048576:.2f} MB")
print(f"  flags        : 0x{flags:x}")
print(f"  magic        : {magic!r}")
print(f"  image_size == 实际大小 ? {isz == sz}")
PY
