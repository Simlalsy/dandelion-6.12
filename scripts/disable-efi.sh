#!/bin/bash
# 关掉 EFI，让 Image 的第一个字是真正的分支指令（和原厂 kernel 一致）
# 原厂 code0 = 0x145d0000 (b 指令)，我们的是 0xfa405a4d (PE/DOS 头 "MZ@...")
# 如果 LK 是"跳到镜像偏移 0"，那我们这条不是无害指令，会直接跑飞
set -u
A=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/out
cd "$A" || exit 1

echo "=== 修改前 code0 ==="
python3 - <<'PY'
import struct
h = open('/root/src/ack-6.12/arch/arm64/boot/Image','rb').read(64)
c0, c1, to, sz, fl = struct.unpack('<IIQQQ', h[:32])
print(f"  code0=0x{c0:08x}  code1=0x{c1:08x}  pe_off=0x{struct.unpack('<I',h[60:64])[0]:x}")
PY

echo
echo "=== 关闭 EFI ==="
scripts/config --file .config --disable EFI
make ARCH=arm64 LLVM=1 olddefconfig >/dev/null 2>&1
grep -E '^CONFIG_EFI|^# CONFIG_EFI ' .config | head -5

echo
echo "=== 重建 ==="
make ARCH=arm64 LLVM=1 -j16 Image Image.gz >/tmp/build-noefi.log 2>&1
RC=$?
echo "  rc=$RC"
[ $RC -ne 0 ] && { tail -25 /tmp/build-noefi.log; exit 1; }

echo
echo "=== 修改后 code0 ==="
python3 - <<'PY'
import struct
h = open('/root/src/ack-6.12/arch/arm64/boot/Image','rb').read(64)
c0, c1, to, sz, fl = struct.unpack('<IIQQQ', h[:32])
print(f"  code0=0x{c0:08x}  (原厂 0x145d0000 是 b 指令)")
print(f"  code1=0x{c1:08x}")
print(f"  text_offset=0x{to:x}  image_size=0x{sz:x} ({sz/1024/1024:.2f} MiB)  flags=0x{fl:x}")
print(f"  magic='{h[56:60].decode()}'  pe_off=0x{struct.unpack('<I',h[60:64])[0]:x}")
PY

cp arch/arm64/boot/Image.gz "$OUT/Image.gz"
cp arch/arm64/boot/Image "$OUT/Image"
ls -lh "$OUT/Image.gz"
echo "  error: $(grep -c 'Error' /tmp/build-noefi.log || true)  warning: $(grep -c 'warning:' /tmp/build-noefi.log || true)"
