import sys, struct, os

path = sys.argv[1]
data = open(path, "rb").read()
print("expdb size: %d bytes (%.2f MB)" % (len(data), len(data)/1048576.0))

MAGIC = b"MTKRC001"
hits = []
start = 0
while True:
    i = data.find(MAGIC, start)
    if i < 0:
        break
    hits.append(i)
    start = i + 1

if not hits:
    print("\n*** no MTKRC001 magic found - the early ram console never ran, or LK did not dump that region ***")
    # 看看有没有别的东西
    for probe in [b"Booting Linux", b"Linux version 6.", b"Linux version 4."]:
        j = data.find(probe)
        print("  probe %-18s -> %s" % (probe.decode(), ("offset 0x%x" % j) if j >= 0 else "not found"))
    sys.exit(0)

print("\nfound %d magic occurrence(s): %s" % (len(hits), ["0x%x" % h for h in hits]))

for h in hits:
    if h + 16 > len(data):
        continue
    pos   = struct.unpack("<I", data[h+0x0c:h+0x10])[0]
    total = struct.unpack("<I", data[h+0x08:h+0x0c])[0]
    print("\n" + "=" * 70)
    print("magic at 0x%x : write_pos=%d total=%d" % (h, pos, total))
    print("=" * 70)
    if total == 0:
        print("  (empty)")
        continue
    region = data[h:h+0xe0000]
    if len(region) < 0x100:
        continue
    dsize = 0xe0000 - 0x100
    buf = region[0x100:0x100+dsize]
    n = min(total, dsize)
    if total <= dsize:
        text = buf[:total]
    else:
        p = pos % dsize
        text = buf[p:] + buf[:p]
    try:
        s = text.decode("utf-8", "replace")
    except Exception:
        s = text.decode("latin-1", "replace")
    lines = [l for l in s.split("\n") if l.strip()]
    print("--- %d lines ---" % len(lines))
    for l in lines[-400:]:
        print(l)
