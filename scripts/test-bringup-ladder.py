#!/usr/bin/env python3
"""Exercise ladder verification using synthetic images, symbol tables and pmsg rings."""
import gzip
import json
from pathlib import Path
import runpy
from struct import pack_into
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


DECODER = Path(__file__).with_name('decode-bringup-ladder.py')
BASE = 0xffffff00fff90000
TABLE = 0x180
TARGETS = (0x60, 0x64, 0x68, 0x1c0, 0x70, 0x74, 0x78, 0x7c, 0x80)
BOUNDS = ('__initcall_start', *(f'__initcall{i}_start' for i in range(8)), '__initcall_end')


def sequence(reloc=0x80000):
    f = [(BASE + offset + reloc) & 0xffffffff for offset in TARGETS]
    return [f[0], f[1], 0xe10000ee, f[2], 0xe1000000, 0xe1000001, f[3], 0xe1000002,
            f[4], 0xe1000003, f[5], 0xe1000004, f[6], 0xe1000005, f[7], 0xe1000006,
            f[8], 0xe1000007, 0xe1e1b451, 0xe1b451c5, 0xe1f00d00, 0xe1e1f00d,
            0xe1e1f1e1, 0xe1a511c1, 0xe1e1a11a]


def ring(tags):
    raw = bytearray(65536)
    pack_into('<4sII8s', raw, 0, b'DBGC', 0, len(raw) - 12, b'T39ALGN\0')
    pack_into(f'<4sI{len(tags)}I', raw, 0x800, b'T40T', len(tags), *tags)
    return raw


VERSION = b'Linux version 6.12.97-test (private-builder) #89 SMP PREEMPT test'
START = b'[    0.000000] Booting Linux on physical CPU 0x00 [0x1234]\n'


def expdb(banner=VERSION, first=b''):
    data = bytearray(0x1a00 + 0xe0000)
    log = first + START + b'[    0.000000] ' + banner + b'\n'
    pack_into(f'<4sII{len(log)}s', data, 0x1a00 + 0x8f000, b'DBGC', 0, len(log), log)
    pack_into('<4I', data, 0x28 + 4, 1, 0x1a00, 0xe0000, 0xe0000)
    data[0x48:0x56] = b'SYS_PSTORE_RAW'
    data[-65536:] = ring(sequence())
    return data


class LadderTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.record = root / 'private-record'
        self.kernel = root / 'private-image'
        self.symbols = root / 'private-map'
        self.record.write_bytes(ring(sequence()))
        self.image = bytearray(0x200)
        self.image[56:60] = b'ARM\x64'
        pack_into('<Q', self.image, 16, 0x300)
        self.image[0x100:0x100 + len(VERSION) + 2] = VERSION + b'\n\0'
        lines = [f'{BASE:x} T _text', f'{BASE + 0x300:x} B _end', f'{BASE + 0x200:x} D _edata',
                 f'{BASE + 0x100:x} D linux_banner']
        for name, index in zip(BOUNDS, (0, 2, 3, 3, 4, 5, 6, 7, 8, 9)):
            lines.append(f'{BASE + TABLE + 4 * index:x} D {name}')
        for i, target in enumerate(TARGETS):
            pos = TABLE + 4 * i
            pack_into('<i', self.image, pos, target - pos)
            name = 'cpu_suspend_init' if i == 0 else f'private_fn_{i}'
            lines.append(f'{BASE + target:x} t {name}')
        self.map_data = '\n'.join(lines) + '\n'
        self.symbols.write_text(self.map_data, encoding='ascii')
        self.kernel.write_bytes(gzip.compress(self.image))

    def cli(self, *args):
        return subprocess.run([sys.executable, '-I', '-B', str(DECODER), str(self.record), *map(str, args)],
                              capture_output=True, text=True, timeout=10)

    def verify(self, status, *options):
        proc = self.cli('--image-gz', self.kernel, '--symbols', self.symbols, *options)
        self.assertEqual(proc.stderr, '')
        self.assertNotIn('private', proc.stdout)
        self.assertNotIn('0x', proc.stdout)
        stats = json.loads(proc.stdout)
        self.assertEqual(stats['status'], status)
        self.assertEqual(proc.returncode, {'exact': 0, 'invalid': 2}.get(status, 1))
        return stats

    def test_all_levels_signed_prel32_and_wraparound(self):
        stats = self.verify('exact')
        self.assertEqual((stats['expected_entries'], stats['matching_prefix'],
                          stats['expected_functions'], stats['positional_mismatches']), (25, 25, 9, 0))
        self.record.write_bytes(ring(sequence())[12:])
        self.verify('exact')
        self.record.write_bytes(expdb())
        self.verify('exact', '--expdb')

    def test_expdb_requires_linked_banner_even_when_trace_matches(self):
        older = VERSION.replace(b'#89', b'#88')
        for alternate in (older, VERSION.replace(b'test', b'other')):
            self.record.write_bytes(expdb(alternate, START + b'[    0.000000] ' + VERSION + b'\n'))
            result = self.verify('mismatch', '--expdb')
            self.assertEqual((result['trace_status'], result['reason']), ('exact', 'banner_mismatch'))
            self.assertFalse(result['banner_match'])
            self.assertEqual(result['expected_build'], 89)
            self.assertEqual(result['observed_build'], 88 if alternate == older else 89)
        self.record.write_bytes(expdb(VERSION, START + b'[    0.000000] ' + older + b'\n'))
        self.assertTrue(self.verify('exact', '--expdb')['banner_match'])
        changed = expdb()
        changed[-65536 + 0x808] ^= 1
        self.record.write_bytes(changed)
        result = self.verify('mismatch', '--expdb')
        self.assertTrue(result['banner_match'])
        self.assertEqual(result['trace_status'], 'mismatch')

    def test_bad_banner(self):
        self.record.write_bytes(expdb(b'private-broken'))
        self.assertEqual(self.verify('invalid', '--expdb')['reason'], 'missing_build')
        broken = expdb()
        broken[0x1a00 + 0x8f000] = 0
        self.record.write_bytes(broken)
        self.assertEqual(self.verify('invalid', '--expdb')['reason'], 'console')
        self.record.write_bytes(expdb())
        self.symbols.write_text(self.map_data.replace('linux_banner', 'other'), encoding='ascii')
        self.assertEqual(self.verify('invalid', '--expdb')['reason'], 'layout')
        self.symbols.write_text(self.map_data, encoding='ascii')
        self.image[0x100 + len(VERSION) + 1] = 42
        self.kernel.write_bytes(gzip.compress(self.image))
        self.assertEqual(self.verify('invalid', '--expdb')['reason'], 'layout')

    def test_partial_extra_and_same_last_marker(self):
        tags = sequence()
        self.record.write_bytes(ring(tags[:7]))
        self.assertEqual(self.verify('partial')['matching_prefix'], 7)
        self.record.write_bytes(ring(tags + tags[-1:]))
        self.assertEqual(self.verify('mismatch')['unpaired_entries'], 1)
        tags[3], tags[6] = tags[6], tags[3]
        self.record.write_bytes(ring(tags))
        stats = self.verify('mismatch')
        self.assertEqual((stats['matching_prefix'], stats['positional_mismatches']), (3, 2))
        tags = sequence()
        tags[4], tags[5] = tags[5], tags[4]
        self.record.write_bytes(ring(tags))
        self.assertEqual(self.verify('mismatch')['matching_prefix'], 4)

    def test_explicit_relocation_does_not_mask_later_differences(self):
        tags = sequence(0)
        self.record.write_bytes(ring(tags))
        self.verify('mismatch')
        self.verify('exact', '--reloc', '0')
        tags[3] = tags[6]
        self.record.write_bytes(ring(tags))
        self.verify('mismatch', '--reloc', '0')

    def test_bad_record(self):
        invalid_count = ring(sequence())
        pack_into('<I', invalid_count, 0x804, 7601)
        for data in (b'', b'DBGC', ring([]), ring(sequence())[:-1], ring(sequence())[12:0x810], invalid_count):
            self.record.write_bytes(data)
            self.assertEqual(self.verify('invalid')['reason'], 'record')

    def test_invalid_expdb(self):
        data = expdb()
        self.record.write_bytes(data[:-1])
        self.verify('invalid', '--expdb')
        data[0x68:0xa8] = data[0x28:0x68]
        self.record.write_bytes(data)
        self.verify('invalid', '--expdb')
        data = expdb()
        pack_into('<I', data, 0x28 + 16, 0)
        self.record.write_bytes(data)
        self.verify('invalid', '--expdb')
        data = expdb()
        data[-65536] = 0
        self.record.write_bytes(data)
        self.verify('invalid', '--expdb')

    def test_image_limits_and_integrity(self):
        read_image = runpy.run_path(str(DECODER))['arm64_image']
        with patch.dict(read_image.__globals__, MAX_IMAGE=len(self.image) - 1):
            self.assertRaises(ValueError, read_image, self.kernel)
        good = self.kernel.read_bytes()
        for data in (b'', good[:-1], good + good, good + b'trailing', gzip.compress(self.image[:48]),
                     gzip.compress(self.image[:-1])):
            self.kernel.write_bytes(data)
            self.verify('invalid')
        pack_into('<i', self.image, TABLE, 0)
        self.kernel.write_bytes(gzip.compress(self.image))
        self.assertEqual(self.verify('invalid')['reason'], 'layout')

    def test_bad_or_mismatched_symbols(self):
        for data in ('', self.map_data.replace('__initcall_start', '__initcall_start__'),
                     self.map_data + f'{BASE:x} T _text\n',
                     self.map_data.replace(f'{BASE + TARGETS[3]:x} t', f'{BASE + 0x1c4:x} t'),
                     self.map_data.replace(f'{BASE + TABLE + 8:x} D', f'{BASE + TABLE + 15:x} D')):
            self.symbols.write_text(data, encoding='ascii')
            self.verify('invalid')

    def test_redacted_errors(self):
        self.symbols.unlink()
        self.verify('invalid')
        for args in (('--image-gz', self.kernel), ('--expdb',),
                     ('--image-gz', self.kernel, '--reloc', 'private-value')):
            result = self.cli(*args)
            self.assertEqual((result.returncode, result.stderr), (2, ''))
            self.assertEqual(json.loads(result.stdout), {'status': 'invalid', 'reason': 'arguments'})

    def test_legacy_symbolization(self):
        for spelling in ('--symbols', '--sym'):
            result = self.cli(spelling, self.symbols)
            self.assertEqual(result.returncode, 0)
            self.assertIn('cpu_suspend_init', result.stdout)
            self.assertIn('about_to_run_init', result.stdout)


if __name__ == '__main__':
    unittest.main()
