#!/bin/bash
echo "=== build log tail ==="
tail -6 /tmp/build-noefi.log 2>/dev/null || echo "(无日志)"
echo
echo "=== EFI 配置 ==="
grep -E 'CONFIG_EFI=' /root/src/ack-6.12/.config || echo "(CONFIG_EFI 未设置 = 已关闭)"
echo
echo "=== 是否还在编译 ==="
if ps -eo comm | grep -qx make; then echo "编译进行中"; else echo "编译已结束"; fi
echo
echo "=== 当前 Image 头 ==="
python3 - <<'PY'
import struct, os
p='/root/src/ack-6.12/arch/arm64/boot/Image'
if not os.path.exists(p):
    print("  (Image 不存在)"); raise SystemExit
h = open(p,'rb').read(64)
c0, c1, to, sz, fl = struct.unpack('<IIQQQ', h[:32])
print(f"  code0=0x{c0:08x}  code1=0x{c1:08x}")
print(f"  text_offset=0x{to:x}  image_size=0x{sz:x}  flags=0x{fl:x}")
print(f"  magic='{h[56:60].decode()}'  pe_off=0x{struct.unpack('<I',h[60:64])[0]:x}")
print(f"  mtime={os.path.getmtime(p):.0f} size={os.path.getsize(p)}")
PY
