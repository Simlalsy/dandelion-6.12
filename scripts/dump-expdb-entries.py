import sys, struct

p = sys.argv[1]
d = open(p, "rb").read()

# 表项布局（实测）：{ u32 x[8]; char name[32]; } 共 64 字节，name 在偏移 +32
print("=== kedump 条目表 ===")
off = 0x28
entries = []
while off + 64 <= 0x1000:
    vals = struct.unpack("<8I", d[off:off+32])
    name = d[off+32:off+64].split(b"\0")[0]
    if not name.startswith(b"SYS") and not name.startswith(b"KEDUMP"):
        break
    entries.append((name.decode("latin1"), vals))
    print("  %-24s exists=%d type=%d off=0x%-8x size=0x%-8x dsize=0x%x"
          % (name.decode("latin1"), vals[1], vals[0], vals[2], vals[3], vals[4]))
    off += 64

print("\n=== 各条目数据区非零统计 ===")
for name, v in entries:
    o, sz = v[2], v[3]
    if sz == 0 or o + sz > len(d):
        print("  %-24s (跳过)" % name)
        continue
    chunk = d[o:o+sz]
    nz = sum(1 for b in chunk if b)
    print("  %-24s off=0x%-8x size=0x%-8x 非零字节=%d" % (name, o, sz, nz))

# 专门看 pstore 区
for name, v in entries:
    if "PSTORE" in name or "RAMCONSOLE" in name:
        o, sz = v[2], v[3]
        chunk = d[o:o+sz]
        print("\n=== %s @0x%x 头 256 字节 ===" % (name, o))
        for i in range(0, min(256, len(chunk)), 16):
            row = chunk[i:i+16]
            print("  %04x  %-47s  %s" % (i, " ".join("%02x" % b for b in row),
                  "".join(chr(b) if 32 <= b < 127 else "." for b in row)))
        txt = chunk.decode("latin1", "replace")
        print("  含 MTKRC001: %s" % ("MTKRC001" in txt))
        print("  含 Linux version: %s" % ("Linux version" in txt))
