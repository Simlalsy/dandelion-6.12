#!/usr/bin/env python3
"""Validate dandelion's non-A/B LP slot 0 and emit a local, pinned T57 layout."""
import argparse
import hashlib
import struct
from pathlib import Path

SUPER_BYTES = 4831838208
SLOT_BYTES = 65536
PRIMARY = 12288
BACKUP = PRIMARY + 2 * SLOT_BYTES
HEAD_BYTES = PRIMARY + 4 * SLOT_BYTES
NAMES = ('system', 'vendor', 'product', 'system_ext', 'odm')


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def verify_digest(data, offset, label):
    unsigned = data[:offset] + bytes(32) + data[offset + 32:]
    require(hashlib.sha256(unsigned).digest() == data[offset:offset + 32], label)


def parse_layout(head: bytes) -> dict[str, tuple[int, int]]:
    require(len(head) == HEAD_BYTES, 'expected the first 67 4KiB blocks of super')
    geometry = head[4096:4148]
    require(geometry == head[8192:8244], 'geometry copies differ')
    require(struct.unpack('<II32xIII', geometry) == (0x616c4467, 52, SLOT_BYTES, 2, 4096),
            'unsupported geometry')
    verify_digest(geometry, 8, 'geometry digest')
    slot = head[PRIMARY:PRIMARY + SLOT_BYTES]
    require(slot == head[BACKUP:BACKUP + SLOT_BYTES], 'slot 0 copies differ')
    require(struct.unpack_from('<IHHI', slot) == (0x414c5030, 10, 0, 128), 'expected LP 10.0')
    verify_digest(slot[:128], 12, 'header digest')
    size, checksum = struct.unpack_from('<I32s', slot, 44)
    require(size <= SLOT_BYTES - 128, 'oversized tables')
    tables = slot[128:128 + size]
    require(hashlib.sha256(tables).digest() == checksum, 'table digest')

    cursor = 0
    parsed = []
    for i, (fmt, count) in enumerate((('<36sIIII', 5), ('<QIQI', 5), ('<36sIQ', 2), ('<QIIQ36sI', 1))):
        stride = struct.calcsize(fmt)
        require(struct.unpack_from('<III', slot, 80 + i * 12) == (cursor, count, stride),
                'unexpected LP table layout')
        end = cursor + count * stride
        require(end <= size, 'truncated LP table')
        parsed.append(list(struct.iter_unpack(fmt, tables[cursor:end])))
        cursor = end
    require(cursor == size, 'unexpected trailing table bytes')
    partitions, extents, groups, devices = parsed
    first, alignment, skew, capacity, device, flags = devices[0]
    require((first, alignment, skew, capacity, device, flags) ==
            (2048, 512, 0, SUPER_BYTES, b'super'.ljust(36, b'\0'), 0), 'unexpected backing device')
    require(all(flags == 0 for _, flags, _ in groups), 'slotted groups unsupported')
    result = {}
    for raw, attr, index, count, group in partitions:
        name = raw.rstrip(b'\0').decode('ascii')
        require(name in NAMES and name not in result, 'invalid or duplicate partition name')
        require(attr == 1 and count == 1 and index < len(extents) and group == 1,
                'expected a single read-only extent in the main group')
        length, kind, start, source = extents[index]
        require(kind == source == 0 and start >= first and length > 0 and
                start % 8 == length % 8 == 0 and start + length <= capacity // 512,
                'invalid linear extent')
        result[name] = (start * 512, length * 512)
    end = HEAD_BYTES
    for offset, length in sorted(result.values()):
        require(offset >= end, 'overlapping extents')
        end = offset + length
    require(sum(length for _, length in result.values()) <= groups[1][2], 'group limit exceeded')
    return {name: result[name] for name in NAMES}


def emit_header(head: bytes) -> str:
    layout = parse_layout(head)
    size = 128 + struct.unpack_from('<I', head, PRIMARY + 44)[0]
    lines = [f'#define SUPER_BYTES {SUPER_BYTES}UL', f'#define LP_PRIMARY {PRIMARY}',
             f'#define LP_BACKUP {BACKUP}', 'static const struct extent partitions[] = {']
    for name, (offset, length) in layout.items():
        lines.append(f'    {{"{name}", {offset}UL, {length}UL}},')
    lines.append('};')
    for key, data in [('geometry', head[4096:4148]), ('metadata', head[PRIMARY:PRIMARY + size])]:
        lines.append(f'static const unsigned char {key}[] = {{')
        for i in range(0, len(data), 16):
            lines.append('    ' + ', '.join(f'0x{x:02x}' for x in data[i:i + 16]) + ',')
        lines.append('};')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('head', type=Path)
    parser.add_argument('header', type=Path)
    args = parser.parse_args()
    header = emit_header(args.head.read_bytes())
    args.header.write_text(header, encoding='ascii', newline='\n')
    print('Verified geometry, slot 0 primary/backup and five read-only linear extents')
