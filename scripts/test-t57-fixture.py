#!/usr/bin/env python3
"""Validate synthetic LP offsets and reject well-checksummed but invalid metadata."""
import hashlib
from pathlib import Path
import struct
import sys
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from t57_fixture import synthetic_head
from t57_layout import BACKUP, HEAD_BYTES, NAMES, PRIMARY, SLOT_BYTES, SUPER_BYTES, emit_header, parse_layout

MIB = 1 << 20


def changed(table, row, field, fmt, value):
    head = bytearray(synthetic_head())
    slot = head[PRIMARY:PRIMARY + SLOT_BYTES]
    start, _, stride = struct.unpack_from('<III', slot, 80 + 12 * table)
    struct.pack_into(fmt, slot, 128 + start + row * stride + field, value)
    size, = struct.unpack_from('<I', slot, 44)
    slot[48:80] = hashlib.sha256(slot[128:128 + size]).digest()
    slot[12:44] = bytes(32)
    slot[12:44] = hashlib.sha256(slot[:128]).digest()
    for offset in (PRIMARY, BACKUP):
        head[offset:offset + SLOT_BYTES] = slot
    return bytes(head)


class Fixture(unittest.TestCase):
    def test_layout(self):
        head = synthetic_head()
        self.assertEqual(len(head), HEAD_BYTES)
        self.assertEqual(head, synthetic_head())
        layout = parse_layout(head)
        self.assertEqual(tuple(layout), NAMES)
        physical = tuple(sorted(layout, key=layout.get))
        self.assertEqual(physical, ('odm', 'product', 'system_ext', 'vendor', 'system'))
        table = tuple(head[PRIMARY + 128 + i * 52:PRIMARY + 164 + i * 52].rstrip(b'\0').decode() for i in range(5))
        self.assertNotIn(table, (NAMES, physical))
        end = MIB
        for name in physical:
            start, length = layout[name]
            self.assertGreater(start, end)
            self.assertEqual(start % MIB, 4096)
            self.assertEqual(length % 4096, 0)
            self.assertGreaterEqual(length, 16 * MIB)
            end = start + length
        self.assertGreater(layout['system'][0], 1 << 32)
        self.assertEqual(emit_header(head).splitlines()[4:9], [
            f'    {{"{name}", {start}UL, {length}UL}},' for name, (start, length) in layout.items()])

    def test_copies(self):
        for offset, error in ((8192 + 8, 'geometry copies differ'), (BACKUP + 128, 'slot 0 copies differ')):
            head = bytearray(synthetic_head())
            head[offset] ^= 1
            with self.assertRaisesRegex(ValueError, error):
                parse_layout(bytes(head))

    def test_rechecksummed_tables(self):
        first = parse_layout(synthetic_head())['odm'][0] // 512
        for table, row, field, fmt, value, reason in (
                (1, 0, 12, '<Q', 2040, 'invalid linear extent'),
                (1, 0, 12, '<Q', first + 1, 'invalid linear extent'),
                (1, 0, 12, '<Q', SUPER_BYTES // 512 - 8, 'invalid linear extent'),
                (1, 1, 12, '<Q', first + 8, 'overlapping extents'),
                (1, 0, 8, '<I', 1, 'invalid linear extent'),
                (0, 0, 36, '<I', 0, 'single read-only extent'),
                (2, 1, 36, '<I', 1, 'slotted groups unsupported'),
                (3, 0, 60, '<I', 1, 'unexpected backing device')):
            with self.subTest(table=table, field=field, value=value), self.assertRaisesRegex(ValueError, reason):
                parse_layout(changed(table, row, field, fmt, value))


if __name__ == '__main__':
    unittest.main()
