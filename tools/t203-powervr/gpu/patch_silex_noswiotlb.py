#!/usr/bin/env python3
import struct, sys, shutil, os
src = sys.argv[1] if len(sys.argv) > 1 else '/root/src/t202-silex-mod/pvrsrvkm-silex-lockdep.ko'
dst = sys.argv[2] if len(sys.argv) > 2 else '/root/src/t202-silex-mod/pvrsrvkm-silex-lockdep-noswiotlb.ko'
TEXT_OFF = 0x990
data = bytearray(open(src, 'rb').read())
def off(vaddr): return TEXT_OFF + vaddr
# MTKRGXDeviceInit success path: db20 dma_set_coherent_mask(dev, 0xffffffff); db2c b dadc
o1, o2 = off(0xdb2c), off(0xdb30)
orig1, = struct.unpack_from('<I', data, o1)
orig2, = struct.unpack_from('<I', data, o2)
assert orig1 == 0x17ffffec, hex(orig1)   # b dadc
assert orig2 in (0x2a0103e1, 0x2a0003e1), hex(orig2)   # mov w1,w0
# Replace success-path tail with: str xzr,[x19,#1112] ; b dadc
data[o1:o1+4] = struct.pack('<I', 0xF9022E7F)
data[o2:o2+4] = struct.pack('<I', 0x17ffffeb)  # b dadc (from db30)
open(dst, 'wb').write(data)
print('patched', src, '->', dst, 'bytes', len(data))
print('db2c fileoff', hex(o1), hex(struct.unpack_from('<I', data, o1)[0]))
print('db30 fileoff', hex(o2), hex(struct.unpack_from('<I', data, o2)[0]))
