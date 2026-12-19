#!/usr/bin/env python3
"""Dump the initcall order from an arm64 vmlinux that uses PREL32 initcall entries."""
import argparse
import struct
from pathlib import Path

LEVELS = ['early', 'pure', 'core', 'postcore', 'arch', 'subsys', 'fs', 'device', 'late', 'late_sync']


def segments(path):
    data = path.read_bytes()
    shoff, = struct.unpack_from('<Q', data, 0x28)
    shentsize, shnum = struct.unpack_from('<HH', data, 0x3A)
    segs = []
    for i in range(shnum):
        off = shoff + i * shentsize
        name, typ, flags, addr, offset, size = struct.unpack_from('<IIQQQQ', data, off)
        if typ != 8 and size and flags & 2:  # ALLOC non-NOBITS
            segs.append((addr, offset, size))
    return data, segs


def read_va(data, segs, va, n):
    for addr, offset, size in segs:
        if addr <= va < addr + size:
            return data[offset + (va - addr):offset + (va - addr) + n]
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('vmlinux', type=Path)
    ap.add_argument('system_map', type=Path)
    ap.add_argument('--after', default='usbhid')
    ap.add_argument('--count', type=int, default=60)
    ap.add_argument('--list', action='store_true', help='list all entries and exit')
    args = ap.parse_args()
    data, segs = segments(args.vmlinux)
    entries = []
    for line in args.system_map.read_text(errors='replace').splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[2].startswith('__initcall'):
            entries.append((int(parts[0], 16), parts[2]))
    entries.sort()
    names = []
    for va, sym in entries:
        raw = read_va(data, segs, va, 4)
        rel = struct.unpack('<i', raw)[0] if raw else None
        target = va + rel if rel is not None else None
        names.append((va, sym, target))

    if args.list:
        for i, (va, sym, target) in enumerate(names):
            print(i, hex(va), sym, '->', hex(target) if target else '?')
        return

    hit = None
    for i, (va, sym, target) in enumerate(names):
        if args.after in sym:
            hit = i
    if hit is None:
        print('symbol not found; last few:')
        hit = max(0, len(names) - args.count)
    print('total entries:', len(names), 'start index:', hit)
    for i in range(hit, min(hit + args.count, len(names))):
        va, sym, target = names[i]
        print(f'{i:4d} {va:016x} {sym[:110]} -> {target:#x}')


if __name__ == '__main__':
    main()
