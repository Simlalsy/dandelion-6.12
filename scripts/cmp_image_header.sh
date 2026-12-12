#!/bin/bash
# 正确比较 arm64 Image 头（先解压再读 64 字节）
show() {
  local f="$1"; local label="$2"
  if [ ! -f "$f" ]; then echo "$label  (missing)"; return; fi
  case "$f" in
    *.gz) gzip -dc "$f" 2>/dev/null | head -c 64 > /tmp/h.bin ;;
    *)    head -c 64 "$f" > /tmp/h.bin ;;
  esac
  python3 - "$label" <<'PY'
import struct, sys
d = open('/tmp/h.bin','rb').read(64)
c0,c1 = struct.unpack('<II', d[0:8])
tsz, fl, rs, te, oi, ei = struct.unpack('<IIQQQQ', d[8:48])
print("%-26s code0=0x%08x code1=0x%08x text_offset=0x%x image_size=%d flags=0x%x" % (sys.argv[1], c0, c1, tsz, ei, fl))
if c0 & 0xfc000000 == 0x14000000:
    imm = c0 & 0x03ffffff
    if imm & 0x02000000: imm -= 0x04000000
    print("%-26s   code0 is 'b' -> target += %d (0x%x)" % ("", imm*4, imm*4))
PY
}
O=/mnt/e/dandelion-6.12/out
show "$O/official-unpack/kernel"            "official 4.19 (38.63MB)"
show "$O/Image-419n24.gz"                   "ours 4.19 neutron"
show "/root/src/ack-6.12/arch/arm64/boot/Image.gz" "ours 6.12 (current)"
show "$O/Image-clean.gz"                    "ours 6.12 (clean)"
