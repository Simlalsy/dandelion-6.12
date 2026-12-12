#!/bin/bash
set -u
OUT=/mnt/e/dandelion-6.12/out
A=/root/src/ack-6.12
echo "=== 各版本内核大小 ==="
print_one() {
  local f="$1" name="$2"
  [ -f "$f" ] || { printf '  %-22s (无)\n' "$name"; return; }
  local comp=$(stat -c%s "$f")
  local dec=$(gzip -dc "$f" 2>/dev/null | wc -c)
  printf '  %-22s 压缩 %6.2f MB  解压 %6.2f MB\n' "$name" "$(echo "scale=2;$comp/1048576"|bc)" "$(echo "scale=2;$dec/1048576"|bc)"
}
print_one "$OUT/boot-unpack/kernel" "原厂(能启动)"
print_one "$OUT/Image-v0.gz" "V0(无MTK驱动)"
for g in A B C D; do print_one "$OUT/Image-g$g.gz" "组$g"; done
print_one "$OUT/Image.gz" "当前全量"

echo
echo "=== 原厂 image_size 字段（LK 可能按它分配）==="
gzip -dc "$OUT/boot-unpack/kernel" 2>/dev/null | head -c 64 | python3 -c "
import struct,sys
h=sys.stdin.buffer.read(64)
_,_,to,sz,fl=struct.unpack('<IIQQQ',h[:32])
print(f'  原厂 image_size=0x{sz:x} ({sz/1048576:.2f} MB)')
"
python3 - "$A/arch/arm64/boot/Image" <<'PY'
import struct,sys,os
p=sys.argv[1]
if os.path.exists(p):
    h=open(p,'rb').read(64)
    _,_,to,sz,fl=struct.unpack('<IIQQQ',h[:32])
    print(f'  当前 image_size=0x{sz:x} ({sz/1048576:.2f} MB)')
PY
