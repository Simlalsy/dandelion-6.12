#!/usr/bin/env python3
"""把 6.12 Image 的 code0 改成一个真正的分支指令，模仿 4.19 的头部布局。

4.19 官方 Image 头：code0 = 'b primary_entry'，code1 = 0
6.12 defconfig(EFI=n) 头：code0 = nop，code1 = 'b primary_entry'

若 MTK LK 靠"第一个字是不是分支指令"来判断镜像是否可信，nop 就会被拒。
本脚本把 code1 的分支搬到 code0（相对位移 +1 条指令），code1 清零。
"""
import gzip, struct, sys, os

src = sys.argv[1]
dst = sys.argv[2]

raw = gzip.open(src, 'rb').read()
c0, c1 = struct.unpack('<II', raw[0:8])
print("before: code0=0x%08x code1=0x%08x" % (c0, c1))

def is_branch(w):
    return (w & 0xFC000000) == 0x14000000

if is_branch(c0):
    print("code0 already a branch, nothing to do")
    out = raw
elif is_branch(c1):
    imm = c1 & 0x03FFFFFF
    new_imm = (imm + 1) & 0x03FFFFFF          # code0 比 code1 早 4 字节
    new_c0 = 0x14000000 | new_imm
    print("after : code0=0x%08x ('b' +%d) code1=0x00000000" % (new_c0, new_imm * 4))
    out = struct.pack('<II', new_c0, 0) + raw[8:]
else:
    print("ERROR: neither code0 nor code1 is a branch"); sys.exit(1)

with open(dst, 'wb') as f:
    f.write(gzip.compress(out, 9, mtime=0))
print("written:", dst, os.path.getsize(dst), "bytes (gz)")
