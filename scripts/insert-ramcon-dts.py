import sys, re

src, dst = sys.argv[1], sys.argv[2]
t = open(src).read()

node = """
\t\tmtk-ram-console@47c90000 {
\t\t\tcompatible = "mtk-ram-console";
\t\t\treg = <0x00 0x47c90000 0x00 0xe0000>;
\t\t\tno-map;
\t\t};
"""

m = re.search(r"\treserved-memory \{\n((?:\t\t[^\n]*\n)+)", t)
if not m:
    print("  ERROR: reserved-memory node not found")
    sys.exit(1)

head = m.group(1).rstrip("\n").split("\n")
t = t[:m.start(1)] + "\n".join(head) + "\n" + node + t[m.end(1):]
open(dst, "w").write(t)
print("  inserted after %d header lines" % len(head))
