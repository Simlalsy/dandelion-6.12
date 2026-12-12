import sys, struct

p = sys.argv[1]
d = open(p, "rb").read()
print("size: %d\n" % len(d))

NAMES = [
    b"SYS_RAMCONSOLE_RAW", b"SYS_PSTORE_RAW", b"SYS_LAST_KMSG",
    b"SYS_KERNEL_LOG_RAW_0", b"KEDUMP_CRC", b"SYS_MINI_RDUMP",
    b"SYS_LAST_DRAM", b"SYS_RR_DESC_RAW",
]

print("=== 每个条目名出现的位置 ===")
for n in NAMES:
    i = d.find(n)
    print("  %-22s %s" % (n.decode(), ("0x%08x" % i) if i >= 0 else "-"))

# 打印第一个条目名附近的原始结构（疑似表头：name[32] + size + offset）
i = d.find(b"SYS_RAMCONSOLE_RAW")
if i >= 0:
    print("\n=== SYS_RAMCONSOLE_RAW 附近 128 字节 ===")
    base = i - 32
    if base < 0:
        base = 0
    chunk = d[base:base+160]
    for off in range(0, len(chunk), 16):
        row = chunk[off:off+16]
        hexs = " ".join("%02x" % b for b in row)
        text = "".join(chr(b) if 32 <= b < 127 else "." for b in row)
        print("  %08x  %-47s  %s" % (base+off, hexs, text))

# 用 32 位小端解释附近的整数
if i >= 64:
    print("\n=== 表项按 <32s I I I I> 解析（从名字前 32 字节开始）===")
    for k in range(0, 3):
        off = i - 32 + k * 0
        break
    start = i - 32
    for t in range(0, 6):
        s = start + t * 48
        if s + 48 > len(d):
            break
        name = d[s:s+32].split(b"\0")[0]
        vals = struct.unpack("<IIII", d[s+32:s+48])
        if name.startswith(b"SYS") or name.startswith(b"KEDUMP"):
            print("  name=%-24s vals=%s" % (name.decode("latin1"), [hex(v) for v in vals]))

print("\n=== 搜索 4.19 内核日志的起点上下文 ===")
j = d.find(b"Booting Linux")
if j >= 0:
    print("  at 0x%x, 前后 48 字节:" % j)
    print("   hex:", " ".join("%02x" % b for b in d[j-32:j+16]))
    print("   txt:", "".join(chr(b) if 32 <= b < 127 else "." for b in d[j-32:j+16]))
