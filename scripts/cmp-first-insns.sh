#!/bin/bash
# 对比官方 4.19 与我们的 6.12 内核镜像的真实头部与开头几条指令
O=/mnt/e/dandelion-6.12/out
gzip -dc "$O/official-unpack/kernel" > /tmp/off.img 2>/dev/null
gzip -dc /root/src/ack-6.12/arch/arm64/boot/Image.gz > /tmp/n12.img 2>/dev/null
for f in /tmp/off.img /tmp/n12.img; do
  echo "==================== $f $(stat -c%s "$f") bytes ===================="
  echo "-- 前 48 字节 --"
  head -c 48 "$f" | od -A d -t x4
  echo "-- 前 48 字节（按 arm64 头字段解析）--"
  python3 - "$f" <<'PY'
import struct, sys
d=open(sys.argv[1],'rb').read(64)
c0,c1=struct.unpack('<II',d[0:8])
to,isz,fl=struct.unpack('<QQQ',d[8:32])
r1,r2,r3=struct.unpack('<QQQ',d[32:56])
print("  code0=0x%08x code1=0x%08x" % (c0,c1))
print("  text_offset=0x%x image_size=0x%x (%.2f MB) flags=0x%x" % (to,isz,isz/1048576,fl))
print("  res2=0x%x res3=0x%x res4=0x%x" % (r1,r2,r3))
if c0 & 0xfc000000 == 0x14000000:
    imm=c0 & 0x3ffffff
    if imm & 0x2000000: imm-=0x4000000
    print("  code0: b %+d (0x%x)" % (imm*4, imm*4))
if c1 & 0xfc000000 == 0x14000000:
    imm=c1 & 0x3ffffff
    if imm & 0x2000000: imm-=0x4000000
    print("  code1: b %+d (0x%x)" % (imm*4, imm*4))
PY
  echo "-- 反汇编开头 6 条 --"
  aarch64-linux-gnu-objdump -D -b binary -m aarch64 --start-address=0 --stop-address=24 "$f" 2>/dev/null | tail -6
  echo
done
