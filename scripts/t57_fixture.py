#!/usr/bin/env python3
"""In-memory LP 10.0 fixture for the dandelion QEMU super disk."""
import hashlib
import struct

from t57_layout import BACKUP, HEAD_BYTES, NAMES, PRIMARY, SLOT_BYTES, SUPER_BYTES

MIB = 1 << 20
# Physical order differs from both the partition table and the probe's logical order.
EXTENTS = (('odm', 3, 16), ('product', 31, 19), ('system_ext', 509, 17),
           ('vendor', 2053, 18), ('system', 4111, 20))


def synthetic_head() -> bytes:
    geometry = bytearray(struct.pack('<II32xIII', 0x616c4467, 52, SLOT_BYTES, 2, 4096))
    geometry[8:40] = hashlib.sha256(geometry).digest()
    names = [name for name, _, _ in EXTENTS]
    total = sum(length for _, _, length in EXTENTS) * MIB
    # Offset every start by one block to catch accidental MiB rounding.
    rows = (
        ('<36sIIII', [(name.encode(), 1, names.index(name), 1, 1) for name in NAMES[2:] + NAMES[:2]]),
        ('<QIQI', [(length * MIB // 512, 0, (start * MIB + 4096) // 512, 0) for _, start, length in EXTENTS]),
        ('<36sIQ', [(b'default', 0, 0), (b'fixture', 0, total)]),
        ('<QIIQ36sI', [(2048, 512, 0, SUPER_BYTES, b'super', 0)]),
    )
    header = bytearray(128)
    struct.pack_into('<IHHI', header, 0, 0x414c5030, 10, 0, len(header))
    tables = bytearray()
    for i, (fmt, entries) in enumerate(rows):
        struct.pack_into('<III', header, 80 + i * 12, len(tables), len(entries), struct.calcsize(fmt))
        for entry in entries:
            tables.extend(struct.pack(fmt, *entry))
    struct.pack_into('<I32s', header, 44, len(tables), hashlib.sha256(tables).digest())
    header[12:44] = hashlib.sha256(header).digest()
    head = bytearray(HEAD_BYTES)
    for offset in (4096, 8192):
        head[offset:offset + len(geometry)] = geometry
    slot = header + tables
    for offset in (PRIMARY, BACKUP):
        head[offset:offset + len(slot)] = slot
    return bytes(head)
