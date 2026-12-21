#!/usr/bin/env python3
"""Check that a candidate boot image changes only the kernel payload and alignment."""
import argparse
import hashlib
import struct
from pathlib import Path


def parse_header(blob: bytes) -> dict:
    kernel, kernel_addr, ramdisk, ramdisk_addr, second, second_addr = struct.unpack_from('<6I', blob, 8)
    page_size, version = struct.unpack_from('<II', blob, 36)
    rec_size = struct.unpack_from('<I', blob, 1632)[0]
    rec_off = struct.unpack_from('<Q', blob, 1636)[0]
    return {
        'kernel': kernel,
        'kernel_addr': kernel_addr,
        'ramdisk': ramdisk,
        'ramdisk_addr': ramdisk_addr,
        'second': second,
        'second_addr': second_addr,
        'page': page_size,
        'version': version,
        'rec_size': rec_size,
        'rec_off': rec_off,
    }


def align(size: int, alignment: int) -> int:
    return (size + alignment - 1) // alignment * alignment


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('template', type=Path)
    parser.add_argument('candidate', type=Path)
    parser.add_argument('image_gz', type=Path)
    parser.add_argument('--ramdisk-bytes', type=int, default=5260, help='expected gzip ramdisk length')
    args = parser.parse_args()

    template = args.template.read_bytes()
    candidate = args.candidate.read_bytes()
    image = args.image_gz.read_bytes()
    if (args.ramdisk_bytes <= 0 or any(len(b) < 2048 or b[:8] != b'ANDROID!' for b in (template, candidate))):
        parser.error('expected two Android boot images and a positive ramdisk length')
    t = parse_header(template)
    c = parse_header(candidate)
    if t['page'] != 2048 or c['page'] != 2048:
        parser.error('expected 2048-byte boot pages')
    offset = 2048 + align(c['kernel'], 2048)
    ramdisk = candidate[offset:offset + c['ramdisk']]
    checks = {
        'Android boot page size 2048': t['page'] == c['page'] == 2048,
        'Android boot header version 2': t['version'] == c['version'] == 2,
        f'diagnostic ramdisk preserved at {args.ramdisk_bytes} bytes': (
            t['ramdisk'] == c['ramdisk'] == len(ramdisk) == args.ramdisk_bytes and ramdisk[:2] == b'\x1f\x8b'),
        'header unchanged except kernel size and id': (template[12:576] == candidate[12:576] and
                                                       template[608:2048] == candidate[608:2048]),
        'zero kernel padding': not any(candidate[2048 + c['kernel']:offset]),
        'v2 payload digest and padding': candidate[576:608] == hashlib.sha1(image + ramdisk).digest() + bytes(12),
        'second and recovery_dtbo stages unused': t['second'] == c['second'] == t['second_addr'] == c['second_addr'] == 0 and t['rec_size'] == c['rec_size'] == 0,
        'header kernel size equals Image.gz size': c['kernel'] == len(image),
        'kernel payload equals Image.gz': candidate[2048:2048 + c['kernel']] == image,
        'dandelion kernel and ramdisk load addresses': (c['kernel_addr'], c['ramdisk_addr']) == (0x40080000, 0x51b00000),
    }
    old_tail = template[2048 + align(t['kernel'], 2048):]
    new_tail = candidate[2048 + align(c['kernel'], 2048):]
    checks['ramdisk and trailing data unchanged'] = old_tail == new_tail

    print(f'template {args.template.name} size {len(template)} sha256 {hashlib.sha256(template).hexdigest()}')
    print(f'candidate {args.candidate.name} size {len(candidate)} sha256 {hashlib.sha256(candidate).hexdigest()}')
    print(f'kernel template {t["kernel"]} candidate {c["kernel"]} image_gz {len(image)}')
    print(f'kernel_addr {c["kernel_addr"]:#x} ramdisk_size {c["ramdisk"]} ramdisk_offset {c["ramdisk_addr"]:#x}')
    print(f'payload_offset template {2048 + align(t["kernel"], 2048)} candidate {2048 + align(c["kernel"], 2048)}')
    print(f'tail_bytes {len(new_tail)} tail_sha256 {hashlib.sha256(new_tail).hexdigest()}')

    failed = False
    for name, ok in checks.items():
        print(f'{"PASS" if ok else "FAIL"}: {name}')
        failed |= not ok
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
