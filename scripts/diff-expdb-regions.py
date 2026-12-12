import sys

def entries(path):
    d = open(path, "rb").read()
    out = {}
    off = 0x28
    while off + 64 <= 0x1000:
        v = d[off:off+32]
        import struct
        vals = struct.unpack("<8I", v)
        name = d[off+32:off+64].split(b"\0")[0]
        if not name.startswith(b"SYS") and not name.startswith(b"KEDUMP"):
            break
        out[name.decode("latin1")] = (vals[2], vals[3], d[vals[2]:vals[2]+vals[3]])
        off += 64
    return d, out

a_path, b_path = sys.argv[1], sys.argv[2]
da, ea = entries(a_path)
db, eb = entries(b_path)

print("=== 整体是否相同 ===")
print("  %s   %d bytes" % (a_path, len(da)))
print("  %s   %d bytes" % (b_path, len(db)))
print("  identical: %s" % (da == db))

print("\n=== 各条目差异 ===")
for k in ea:
    if k not in eb:
        print("  %-24s only in first" % k)
        continue
    pa, pb = ea[k][2], eb[k][2]
    diff = sum(1 for x, y in zip(pa, pb) if x != y)
    print("  %-24s differing bytes = %d" % (k, diff))

print("\n=== SYS_PSTORE_RAW 头 32 字节对比 ===")
for tag, e in (("A", ea), ("B", eb)):
    if "SYS_PSTORE_RAW" in e:
        h = e["SYS_PSTORE_RAW"][2][:32]
        print("  %s: %s" % (tag, " ".join("%02x" % x for x in h)))
        print("     %s" % "".join(chr(x) if 32 <= x < 127 else "." for x in h))

print("\n=== 搜索 MTKRCK1 / MTKRC001 ===")
for tag, d in (("A", da), ("B", db)):
    print("  %s: MTKRCK1=%s  MTKRC001=%s" % (tag,
          b"MTKRCK1" in d, b"MTKRC001" in d))
