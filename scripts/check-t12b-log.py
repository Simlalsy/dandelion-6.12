import sys
p = sys.argv[1]
d = open(p, "rb").read()
print("expdb size: %d" % len(d))

probes = [
    b"ignore_loglevel",
    b"rdinit=/nonexistent",
    b"panic=0",
    b"Kernel command line",
    b"Linux version 4.19",
    b"Linux version 6.12",
    b"MTKRC001",
    b"RAM_CONSOLE pstore_addr",
]
for pr in probes:
    i = d.find(pr)
    print("  %-28s -> %s" % (pr.decode(), ("0x%x" % i) if i >= 0 else "NOT FOUND"))

i = d.find(b"Kernel command line")
while i >= 0:
    end = d.find(b"\n", i)
    print("\n[cmdline @0x%x]" % i)
    print("  " + d[i:end].decode("utf-8", "replace"))
    i = d.find(b"Kernel command line", end)
    if i > 0 and i > 19000000:
        break
