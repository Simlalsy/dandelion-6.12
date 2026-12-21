#!/usr/bin/env python3
"""Exercise boot v2 verifiers on synthetic fixtures and optional archived originals."""
import gzip
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'out'


def invoke(script, *args):
    return subprocess.run([sys.executable, '-B', str(ROOT / 'scripts' / script), *map(str, args)],
                          capture_output=True, text=True, timeout=25)


def changed(blob, offset, value=0x5a):
    result = bytearray(blob)
    result[offset] ^= value
    return bytes(result)


def boot_v2(kernel, ramdisk):
    header = bytearray(2048)
    struct.pack_into('<8s9I', header, 0, b'ANDROID!', len(kernel), 0x40080000,
                     len(ramdisk), 0x51b00000, 0, 0, 0, 2048, 2)
    header[576:596] = hashlib.sha1(kernel + ramdisk).digest()
    return (header + kernel + bytes(-len(kernel) % 2048) + ramdisk + bytes(-len(ramdisk) % 2048)
            + b'\xd0\x0d\xfe\xed' + bytes(8192))


class BootFixture(unittest.TestCase):
    out = None

    @classmethod
    def setUpClass(cls):
        if cls.out is not None:
            return
        tmp = tempfile.TemporaryDirectory(prefix='boot-v2-fixtures-')
        cls.addClassCleanup(tmp.cleanup)
        cls.out = Path(tmp.name)
        kernels = [gzip.compress(bytes(n), compresslevel=0, mtime=0) for n in (512, 2600)]
        legacy, original, updated = [gzip.compress(str(n).encode(), mtime=0).ljust(n, b'\0')
                                     for n in (5260, 24571, 24858)]
        samples = {
            'boot-t53-smi-m4u-swiotlb-force-diag.img': boot_v2(kernels[0], legacy),
            'boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img': boot_v2(kernels[1], legacy),
            'Image-t54-clock-providers.gz': kernels[1],
            'boot-t74-inline-offline.img': boot_v2(kernels[0], original),
            'boot-t75-load-trace-offline.img': boot_v2(kernels[1], original),
            'boot-t76-verified-roles-offline.img': boot_v2(kernels[1], updated),
            't74-inline-Image.gz': kernels[0], 't75-load-trace-Image.gz': kernels[1],
            't72-verified-dm.cpio.gz': original, 't76-verified-roles.cpio.gz': updated,
        }
        for name, data in samples.items():
            (cls.out / name).write_bytes(data)


class BootImage(BootFixture):
    def test_legacy_and_explicit_ramdisk_lengths(self):
        old = invoke('verify-boot-image.py', self.out / 'boot-t53-smi-m4u-swiotlb-force-diag.img',
                     self.out / 'boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img',
                     self.out / 'Image-t54-clock-providers.gz')
        self.assertEqual(old.returncode, 0, old.stdout + old.stderr)
        self.assertIn('diagnostic ramdisk preserved at 5260 bytes', old.stdout)
        new = invoke('verify-boot-image.py', '--ramdisk-bytes', '24571', self.out / 'boot-t74-inline-offline.img',
                     self.out / 'boot-t75-load-trace-offline.img', self.out / 't75-load-trace-Image.gz')
        self.assertEqual(new.returncode, 0, new.stdout + new.stderr)
        wrong_length = invoke('verify-boot-image.py', self.out / 'boot-t74-inline-offline.img',
                              self.out / 'boot-t75-load-trace-offline.img', self.out / 't75-load-trace-Image.gz')
        self.assertEqual(wrong_length.returncode, 1, wrong_length.stdout + wrong_length.stderr)

    def test_mutations_are_rejected(self):
        candidate = (self.out / 'boot-t75-load-trace-offline.img').read_bytes()
        kernel = (self.out / 't75-load-trace-Image.gz').read_bytes()
        offset = 2048 + (len(kernel) + 2047) // 2048 * 2048
        self.assertEqual(struct.unpack_from('<I', candidate, 8)[0], len(kernel))
        self.assertEqual(candidate[offset:offset + 24571], (self.out / 't72-verified-dm.cpio.gz').read_bytes())
        self.assertLess(offset + 100, len(candidate))
        self.assertLess(2048 + len(kernel), offset)
        cases = {
            'kernel payload': changed(candidate, 2048 + 64),
            'ramdisk payload': changed(candidate, offset + 100),
            'header cmdline': changed(candidate, 700),
            'digest': changed(candidate, 590),
            'padding after kernel': changed(candidate, 2048 + len(kernel)),
            'kernel address': struct.pack('<I', 0x40080001).join((candidate[:12], candidate[16:])),
        }
        with tempfile.TemporaryDirectory(prefix='boot-image-tests-') as name:
            directory = Path(name)
            for label, blob in cases.items():
                with self.subTest(label=label):
                    path = directory / 'candidate.img'
                    path.write_bytes(blob)
                    result = invoke('verify-boot-image.py', '--ramdisk-bytes', '24571',
                                    self.out / 'boot-t74-inline-offline.img', path,
                                    self.out / 't75-load-trace-Image.gz')
                    self.assertEqual(result.returncode, 1, label + '\n' + result.stdout + result.stderr)
                    self.assertIn('FAIL:', result.stdout, label)
            with self.subTest(label='bad magic and short image'):
                for payload in (b'NOTBOOT!' + candidate[8:], candidate[:2047]):
                    path.write_bytes(payload)
                    result = invoke('verify-boot-image.py', self.out / 'boot-t74-inline-offline.img', path,
                                    self.out / 't75-load-trace-Image.gz')
                    self.assertEqual(result.returncode, 2, label + '\n' + result.stdout + result.stderr)
            path.write_bytes(candidate)
            wrong_image = invoke('verify-boot-image.py', '--ramdisk-bytes', '24571',
                                 self.out / 'boot-t74-inline-offline.img', path,
                                 self.out / 't74-inline-Image.gz')
            self.assertEqual(wrong_image.returncode, 1, wrong_image.stdout + wrong_image.stderr)


class RamdiskImage(BootFixture):
    def test_unchanged_ramdisk_is_not_a_replacement(self):
        # T75 retains T74's exact ramdisk and must not pass a verifier claiming it was refreshed.
        result = invoke('verify-boot-ramdisk.py', self.out / 'boot-t74-inline-offline.img',
                        self.out / 'boot-t75-load-trace-offline.img', self.out / 't75-load-trace-Image.gz',
                        self.out / 't72-verified-dm.cpio.gz')
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn('FAIL: template ramdisk was replaced', result.stdout)

    def test_positive_and_mutations(self):
        template = (self.out / 'boot-t75-load-trace-offline.img').read_bytes()
        candidate = (self.out / 'boot-t76-verified-roles-offline.img').read_bytes()
        kernel = (self.out / 't75-load-trace-Image.gz').read_bytes()
        ramdisk = (self.out / 't76-verified-roles.cpio.gz').read_bytes()
        positive = invoke('verify-boot-ramdisk.py', self.out / 'boot-t75-load-trace-offline.img',
                          self.out / 'boot-t76-verified-roles-offline.img', self.out / 't75-load-trace-Image.gz',
                          self.out / 't76-verified-roles.cpio.gz')
        self.assertEqual(positive.returncode, 0, positive.stdout + positive.stderr)
        offset = 2048 + (len(kernel) + 2047) // 2048 * 2048
        tail = offset + (len(ramdisk) + 2047) // 2048 * 2048
        self.assertLess(tail, len(candidate))
        cases = {
            'ramdisk payload': changed(candidate, offset + 100),
            'header cmdline': changed(candidate, 700),
            'digest': changed(candidate, 590),
            'ramdisk padding': changed(candidate, offset + len(ramdisk)),
            'trailing dtb': changed(candidate, tail + 4096),
        }
        with tempfile.TemporaryDirectory(prefix='boot-ramdisk-tests-') as name:
            directory = Path(name)
            for label, blob in cases.items():
                with self.subTest(label=label):
                    path = directory / 'candidate.img'
                    path.write_bytes(blob)
                    result = invoke('verify-boot-ramdisk.py', self.out / 'boot-t75-load-trace-offline.img', path,
                                    self.out / 't75-load-trace-Image.gz', self.out / 't76-verified-roles.cpio.gz')
                    self.assertEqual(result.returncode, 1, label + '\n' + result.stdout + result.stderr)
                    self.assertIn('FAIL:', result.stdout, label)
            path.write_bytes(candidate)
            with self.subTest(label='different gzip contents'):
                result = invoke('verify-boot-ramdisk.py', self.out / 'boot-t75-load-trace-offline.img', path,
                                self.out / 't75-load-trace-Image.gz', self.out / 't72-verified-dm.cpio.gz')
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            with self.subTest(label='wrong page size and short image'):
                for payload in (struct.pack('<I', 4096).join((candidate[:36], candidate[40:])), candidate[:2047]):
                    path.write_bytes(payload)
                    result = invoke('verify-boot-ramdisk.py', self.out / 'boot-t75-load-trace-offline.img', path,
                                    self.out / 't75-load-trace-Image.gz', self.out / 't76-verified-roles.cpio.gz')
                    self.assertEqual(result.returncode, 2, result.stdout + result.stderr)


@unittest.skipUnless(all((OUT / name).is_file() for name in (
    'boot-t53-smi-m4u-swiotlb-force-diag.img', 'boot-t54-clock-providers-smi-m4u-swiotlb-force-diag.img',
    'Image-t54-clock-providers.gz', 'boot-t74-inline-offline.img', 'boot-t75-load-trace-offline.img',
    't74-inline-Image.gz', 't75-load-trace-Image.gz', 't72-verified-dm.cpio.gz')),
    'private kernel fixtures unavailable')
class ArchivedBootImage(BootImage):
    out = OUT


@unittest.skipUnless(all((OUT / name).is_file() for name in (
    'boot-t74-inline-offline.img', 'boot-t75-load-trace-offline.img', 'boot-t76-verified-roles-offline.img',
    't75-load-trace-Image.gz', 't72-verified-dm.cpio.gz', 't76-verified-roles.cpio.gz')),
    'private ramdisk fixtures unavailable')
class ArchivedRamdiskImage(RamdiskImage):
    out = OUT


if __name__ == '__main__':
    unittest.main()
